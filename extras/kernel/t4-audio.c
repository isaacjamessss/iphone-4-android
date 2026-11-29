/*
 * t4-audio: minimal PCM sink for the iPhone 4 (n92ap) RAM port.
 *
 * /dev/t4audio: write() 16-bit little-endian stereo PCM at 44.1 kHz (L,R interleaved).
 * Each frame becomes one packed I2S0 TX FIFO word (L<<16 | R). A high-resolution timer
 * (hardirq context) tops the 16-entry FIFO up every ~200 us from a 0.74 s ring buffer,
 * so userspace is never on the critical path and the CPU cost is a few percent.
 * (CDMA peripheral 0x1a would be cheaper but does not get I2S DMA requests yet: see
 * docs/SESSION-2026-11-28-SOUND.md.)
 *
 * Codec (CS42L61) and I2S0 clocking are NOT set up here: userspace t4-audio-init does that
 * once at boot (it shares the I2C0 bus lock with the PMU helpers).
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/wait.h>
#include <linux/sched.h>
#include <linux/mutex.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/io.h>
#include <linux/switch.h>
#include <linux/workqueue.h>

#define I2S0_PA		0x84500400
#define I2S_TXCOM	0x08
#define I2S_TXFIFO	0x10
#define I2S_STATUS	0x3c
#define FIFO_LEVEL(st)	(((st) >> 7) & 0x1f)

#define RING_WORDS	32768		/* 0.74 s at 44.1 kHz; power of two */
#define RING_MASK	(RING_WORDS - 1)

static int period_us = 80;		/* timer period (user-tuned 2026-11-29: 150 us -> audible FIFO starvation) */
module_param(period_us, int, 0644);
static int fifo_target = 15;		/* fill level; status level field is 4 bits, so <= 15 */
module_param(fifo_target, int, 0644);

static void __iomem *i2s;

/* Headphone jack: GPIO 0x2c (pad reg 0xBFA0002C) bit0 = 1 when plugged. Published to Android as the
 * standard "h2w" switch (state 2 = headphones without mic) so WiredAccessoryObserver/AudioService see it.
 * Codec routing itself is done by the root t4-jack daemon (needs the shared I2C0 lock). */
#define JACK_GPIO_PA	0xBFA0002C	/* WRONG PIN: DT says GPIO 0x103 = baseband reset_det. Real sense = Mikey CD3282. */
static int jack_poll;			/* off until the real headset sense is wired in */
module_param(jack_poll, int, 0644);
static void __iomem *jack_reg;
static struct switch_dev t4a_h2w = { .name = "h2w" };
static struct delayed_work t4a_jack_work;
static int jack_last = -1, jack_same;

static void t4a_jack_poll(struct work_struct *w)
{
	int v = readl(jack_reg) & 1;

	jack_same = (v == jack_last) ? jack_same + 1 : 0;
	jack_last = v;
	if (jack_same == 2 && switch_get_state(&t4a_h2w) != (v ? 2 : 0))
		switch_set_state(&t4a_h2w, v ? 2 : 0);	/* stable for 3 samples (~0.6 s) */
	schedule_delayed_work(&t4a_jack_work, msecs_to_jiffies(200));
}
static u32 *ring;
static volatile unsigned int r_head, r_tail;	/* head: writer, tail: timer */
static struct hrtimer t4a_timer;
static int t4a_running;
static unsigned long t4a_frames, t4a_underruns, t4a_ticks;
static unsigned long t4a_starved;	/* ticks that found the FIFO empty while data was queued = audible skip */
static s64 t4a_last_ns, t4a_max_gap_ns;	/* longest interval between ticks (timer lateness) */
static unsigned long t4a_gap_hist[6];	/* gaps: <150us, <300, <600, <1ms, <5ms, >=5ms */
static DEFINE_MUTEX(t4a_wlock);
static DECLARE_WAIT_QUEUE_HEAD(t4a_wq);

static unsigned int ring_used(void) { return (r_head - r_tail) & 0xffffffff; }

static enum hrtimer_restart t4a_tick(struct hrtimer *t)
{
	u32 lvl = FIFO_LEVEL(readl(i2s + I2S_STATUS));
	int n = 0;

	t4a_ticks++;
	{
		s64 now = ktime_to_ns(ktime_get()), gap = t4a_last_ns ? now - t4a_last_ns : 0;
		if (gap > t4a_max_gap_ns)
			t4a_max_gap_ns = gap;
		if (t4a_last_ns)
			t4a_gap_hist[gap < 150000 ? 0 : gap < 300000 ? 1 : gap < 600000 ? 2 : gap < 1000000 ? 3 : gap < 5000000 ? 4 : 5]++;
		t4a_last_ns = now;
		if (lvl == 0 && r_tail != r_head)
			t4a_starved++;
	}
	if (lvl > 15)
		lvl = 15;
	while (lvl + n < fifo_target && n < 16) {	/* hard cap: never spin in hardirq if the I2S stalls */
		if (r_tail == r_head) {
			if (lvl + n < 2)
				t4a_underruns++;
			break;
		}
		writel(ring[r_tail & RING_MASK], i2s + I2S_TXFIFO);
		r_tail++;
		n++;
	}
	t4a_frames += n;
	if (ring_used() < RING_WORDS / 2)
		wake_up_interruptible(&t4a_wq);
	if (r_tail == r_head && lvl + n == 0) {	/* drained: stop until the next write */
		t4a_running = 0;
		t4a_last_ns = 0;
		return HRTIMER_NORESTART;
	}
	hrtimer_forward_now(t, ktime_set(0, period_us * 1000));
	return HRTIMER_RESTART;
}

static void t4a_kick(void)
{
	if (!t4a_running) {
		t4a_running = 1;
		writel(0xC, i2s + I2S_TXCOM);	/* TX running (as left by t4-audio-init) */
		hrtimer_start(&t4a_timer, ktime_set(0, period_us * 1000), HRTIMER_MODE_REL);
	}
}

static ssize_t t4a_write(struct file *f, const char __user *ubuf, size_t len, loff_t *off)
{
	size_t done = 0;
	static u32 tmp[512];

	len &= ~3;
	mutex_lock(&t4a_wlock);
	while (done < len) {
		size_t n, i, room;

		if (wait_event_interruptible(t4a_wq, ring_used() < RING_WORDS - 512)) {
			mutex_unlock(&t4a_wlock);
			return done ? done : -ERESTARTSYS;
		}
		room = (RING_WORDS - ring_used()) * 4;
		n = min3(room, len - done, sizeof(tmp));
		if (copy_from_user(tmp, ubuf + done, n)) {
			mutex_unlock(&t4a_wlock);
			return done ? done : -EFAULT;
		}
		for (i = 0; i < n / 4; i++) {
			u32 w = tmp[i];		/* LE frame: low half = L, high half = R */
			ring[(r_head + i) & RING_MASK] = (w << 16) | (w >> 16);
		}
		wmb();
		r_head += n / 4;
		done += n;
		t4a_kick();
	}
	mutex_unlock(&t4a_wlock);
	return done;
}

static ssize_t t4a_read(struct file *f, char __user *ubuf, size_t len, loff_t *off)
{
	char s[320];
	int n = snprintf(s, sizeof(s), "frames %lu underruns %lu ticks %lu queued %u running %d period %dus target %d\n"
			 "starved %lu maxgap %lldus gaps <150us %lu <300 %lu <600 %lu <1ms %lu <5ms %lu >=5ms %lu\n",
			 t4a_frames, t4a_underruns, t4a_ticks, ring_used(), t4a_running, period_us, fifo_target,
			 t4a_starved, (long long)div_s64(t4a_max_gap_ns, 1000), t4a_gap_hist[0], t4a_gap_hist[1], t4a_gap_hist[2],
			 t4a_gap_hist[3], t4a_gap_hist[4], t4a_gap_hist[5]);
	return simple_read_from_buffer(ubuf, len, off, s, n);
}

static const struct file_operations t4a_fops = {
	.owner = THIS_MODULE,
	.write = t4a_write,
	.read = t4a_read,
};

static struct miscdevice t4a_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "t4audio",
	.fops = &t4a_fops,
	.mode = 0666,
};

static int __init t4a_init(void)
{
	i2s = ioremap(I2S0_PA, 0x1000);
	ring = kzalloc(RING_WORDS * 4, GFP_KERNEL);
	if (!i2s || !ring)
		return -ENOMEM;
	hrtimer_init(&t4a_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	t4a_timer.function = t4a_tick;
	jack_reg = ioremap(JACK_GPIO_PA & ~0xfff, 0x1000);
	if (jack_poll && jack_reg && !switch_dev_register(&t4a_h2w)) {
		jack_reg += JACK_GPIO_PA & 0xfff;
		INIT_DELAYED_WORK(&t4a_jack_work, t4a_jack_poll);
		schedule_delayed_work(&t4a_jack_work, HZ);
	}
	pr_info("t4-audio: /dev/t4audio (hrtimer PIO, %d us, hres %d), h2w jack switch\n", period_us, hrtimer_is_hres_active(&t4a_timer));
	return misc_register(&t4a_misc);
}
late_initcall(t4a_init);
MODULE_LICENSE("GPL");
