/* audio.primary.appleipodtouch4g.so - ICS 4.0 audio HAL for the iPhone 4 RAM port.
 * Output only: 44.1 kHz, 16-bit, stereo PCM written straight to /dev/t4audio (kernel CDMA
 * -> I2S0 -> CS42L61 headphones). Volume is left to AudioFlinger's software mixer.
 * Struct layouts = AOSP android-4.0.4 hardware/libhardware/include/hardware/audio.h (aosp/).
 * Links against the phone's bionic libc.so (malloc/strdup: AudioFlinger free()s our strings).
 * Build: sound/hal/build.sh */
typedef unsigned int uint32_t; typedef unsigned short uint16_t; typedef int int32_t;
typedef unsigned int size_t; typedef int ssize_t; typedef unsigned char bool;

extern void *calloc(size_t, size_t);
extern void free(void *);
extern char *strdup(const char *);
extern int open(const char *, int, ...);
extern ssize_t write(int, const void *, size_t);
extern int close(int);
extern int usleep(unsigned long);
extern int __android_log_print(int, const char *, const char *, ...);
#define LOGI(...) __android_log_print(4, "t4audio_hal", __VA_ARGS__)

#define TAG(a,b,c,d) (((a)<<24)|((b)<<16)|((c)<<8)|(d))
struct hw_module_t;
struct hw_device_t;
struct hw_module_methods_t { int (*open)(const struct hw_module_t *, const char *, struct hw_device_t **); };
struct hw_module_t {
    uint32_t tag; uint16_t version_major, version_minor;
    const char *id, *name, *author;
    struct hw_module_methods_t *methods;
    void *dso;
    uint32_t reserved[32 - 7];
};
struct hw_device_t {
    uint32_t tag, version;
    struct hw_module_t *module;
    uint32_t reserved[12];
    int (*close)(struct hw_device_t *);
};
typedef void *effect_handle_t;
struct audio_stream {
    uint32_t (*get_sample_rate)(const struct audio_stream *);
    int (*set_sample_rate)(struct audio_stream *, uint32_t);
    size_t (*get_buffer_size)(const struct audio_stream *);
    uint32_t (*get_channels)(const struct audio_stream *);
    int (*get_format)(const struct audio_stream *);
    int (*set_format)(struct audio_stream *, int);
    int (*standby)(struct audio_stream *);
    int (*dump)(const struct audio_stream *, int);
    uint32_t (*get_device)(const struct audio_stream *);
    int (*set_device)(struct audio_stream *, uint32_t);
    int (*set_parameters)(struct audio_stream *, const char *);
    char *(*get_parameters)(const struct audio_stream *, const char *);
    int (*add_audio_effect)(const struct audio_stream *, effect_handle_t);
    int (*remove_audio_effect)(const struct audio_stream *, effect_handle_t);
};
struct audio_stream_out {
    struct audio_stream common;
    uint32_t (*get_latency)(const struct audio_stream_out *);
    int (*set_volume)(struct audio_stream_out *, float, float);
    ssize_t (*write)(struct audio_stream_out *, const void *, size_t);
    int (*get_render_position)(const struct audio_stream_out *, uint32_t *);
};
struct audio_stream_in;
struct audio_hw_device {
    struct hw_device_t common;
    uint32_t (*get_supported_devices)(const struct audio_hw_device *);
    int (*init_check)(const struct audio_hw_device *);
    int (*set_voice_volume)(struct audio_hw_device *, float);
    int (*set_master_volume)(struct audio_hw_device *, float);
    int (*set_mode)(struct audio_hw_device *, int);
    int (*set_mic_mute)(struct audio_hw_device *, bool);
    int (*get_mic_mute)(const struct audio_hw_device *, bool *);
    int (*set_parameters)(struct audio_hw_device *, const char *);
    char *(*get_parameters)(const struct audio_hw_device *, const char *);
    size_t (*get_input_buffer_size)(const struct audio_hw_device *, uint32_t, int, int);
    int (*open_output_stream)(struct audio_hw_device *, uint32_t, int *, uint32_t *, uint32_t *, struct audio_stream_out **);
    void (*close_output_stream)(struct audio_hw_device *, struct audio_stream_out *);
    int (*open_input_stream)(struct audio_hw_device *, uint32_t, int *, uint32_t *, uint32_t *, uint32_t, struct audio_stream_in **);
    void (*close_input_stream)(struct audio_hw_device *, struct audio_stream_in *);
    int (*dump)(const struct audio_hw_device *, int);
};

#define RATE 44100
#define FMT_PCM16 1                 /* AUDIO_FORMAT_PCM_16_BIT */
#define CH_STEREO 3                 /* AUDIO_CHANNEL_OUT_STEREO */
#define OUT_DEVICES (0x2 | 0x4 | 0x8)   /* SPEAKER | WIRED_HEADSET | WIRED_HEADPHONE */
#define BUF_BYTES 4096              /* 1024 frames per AudioFlinger write */

struct t4_out { struct audio_stream_out s; int fd; uint32_t device; uint32_t frames; };

static int out_open_dev(struct t4_out *o)
{
    if (o->fd < 0) {
        o->fd = open("/dev/t4audio", 1 /* O_WRONLY */);
        if (o->fd < 0) LOGI("open /dev/t4audio failed: %d", o->fd);
    }
    return o->fd;
}
static uint32_t s_rate(const struct audio_stream *s) { return RATE; }
static int s_set_rate(struct audio_stream *s, uint32_t r) { return r == RATE ? 0 : -22; }
static size_t s_bufsize(const struct audio_stream *s) { return BUF_BYTES; }
static uint32_t s_channels(const struct audio_stream *s) { return CH_STEREO; }
static int s_format(const struct audio_stream *s) { return FMT_PCM16; }
static int s_set_format(struct audio_stream *s, int f) { return f == FMT_PCM16 ? 0 : -22; }
static int s_standby(struct audio_stream *s)
{
    struct t4_out *o = (struct t4_out *)s;
    if (o->fd >= 0) { close(o->fd); o->fd = -1; }   /* kernel pads + plays the tail */
    return 0;
}
static int s_dump(const struct audio_stream *s, int fd) { return 0; }
static uint32_t s_device(const struct audio_stream *s) { return ((const struct t4_out *)s)->device; }
static int s_set_device(struct audio_stream *s, uint32_t d) { ((struct t4_out *)s)->device = d; return 0; }
static int s_set_params(struct audio_stream *s, const char *kv) { return 0; }
static char *s_get_params(const struct audio_stream *s, const char *k) { return strdup(""); }
static int s_effect(const struct audio_stream *s, effect_handle_t e) { return 0; }
static uint32_t o_latency(const struct audio_stream_out *s) { return 50; }   /* reported low: AudioFlinger sizes client buffers from this */
static int o_set_volume(struct audio_stream_out *s, float l, float r) { return -38; } /* -ENOSYS: SW volume */
static ssize_t o_write(struct audio_stream_out *s, const void *buf, size_t bytes)
{
    struct t4_out *o = (struct t4_out *)s;
    size_t done = 0;
    if (out_open_dev(o) < 0) { usleep(bytes * 5669u / 1000u); return bytes; }
    while (done < bytes) {
        ssize_t n = write(o->fd, (const char *)buf + done, bytes - done);
        if (n <= 0) { usleep((bytes - done) * 5669u / 1000u); break; }
        done += n;
    }
    o->frames += bytes / 4;
    return bytes;
}
static int o_render_pos(const struct audio_stream_out *s, uint32_t *f) { return -22; }

static uint32_t d_devices(const struct audio_hw_device *d) { return OUT_DEVICES; }
static int d_init_check(const struct audio_hw_device *d) { return 0; }
static int d_voice_vol(struct audio_hw_device *d, float v) { return 0; }
static int d_master_vol(struct audio_hw_device *d, float v) { return -38; }
static int d_set_mode(struct audio_hw_device *d, int m) { return 0; }
static int d_set_mic_mute(struct audio_hw_device *d, bool m) { return 0; }
static int d_get_mic_mute(const struct audio_hw_device *d, bool *m) { *m = 0; return 0; }
static int d_set_params(struct audio_hw_device *d, const char *kv) { return 0; }
static char *d_get_params(const struct audio_hw_device *d, const char *k) { return strdup(""); }
static size_t d_in_bufsize(const struct audio_hw_device *d, uint32_t r, int f, int c) { return 0; }
static int d_open_out(struct audio_hw_device *d, uint32_t devices, int *format, uint32_t *channels,
                      uint32_t *rate, struct audio_stream_out **out)
{
    struct t4_out *o = calloc(1, sizeof(*o));
    if (!o) return -12;
    o->s.common.get_sample_rate = s_rate; o->s.common.set_sample_rate = s_set_rate;
    o->s.common.get_buffer_size = s_bufsize; o->s.common.get_channels = s_channels;
    o->s.common.get_format = s_format; o->s.common.set_format = s_set_format;
    o->s.common.standby = s_standby; o->s.common.dump = s_dump;
    o->s.common.get_device = s_device; o->s.common.set_device = s_set_device;
    o->s.common.set_parameters = s_set_params; o->s.common.get_parameters = s_get_params;
    o->s.common.add_audio_effect = s_effect; o->s.common.remove_audio_effect = s_effect;
    o->s.get_latency = o_latency; o->s.set_volume = o_set_volume;
    o->s.write = o_write; o->s.get_render_position = o_render_pos;
    o->fd = -1; o->device = devices;
    *format = FMT_PCM16; *channels = CH_STEREO; *rate = RATE;
    *out = &o->s;
    LOGI("output stream opened (devices 0x%x)", devices);
    return 0;
}
static void d_close_out(struct audio_hw_device *d, struct audio_stream_out *s)
{
    s_standby(&s->common);
    free(s);
}
static int d_open_in(struct audio_hw_device *d, uint32_t dev, int *f, uint32_t *c, uint32_t *r,
                     uint32_t ac, struct audio_stream_in **in) { return -38; }
static void d_close_in(struct audio_hw_device *d, struct audio_stream_in *in) { }
static int d_dump(const struct audio_hw_device *d, int fd) { return 0; }
static int d_close(struct hw_device_t *d) { free(d); return 0; }

static int streq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

static int hal_open(const struct hw_module_t *m, const char *name, struct hw_device_t **dev)
{
    struct audio_hw_device *d;
    if (!streq(name, "audio_hw_if")) return -22;
    d = calloc(1, sizeof(*d));
    if (!d) return -12;
    d->common.tag = TAG('H','W','D','T'); d->common.version = 0;
    d->common.module = (struct hw_module_t *)m; d->common.close = d_close;
    d->get_supported_devices = d_devices; d->init_check = d_init_check;
    d->set_voice_volume = d_voice_vol; d->set_master_volume = d_master_vol;
    d->set_mode = d_set_mode; d->set_mic_mute = d_set_mic_mute; d->get_mic_mute = d_get_mic_mute;
    d->set_parameters = d_set_params; d->get_parameters = d_get_params;
    d->get_input_buffer_size = d_in_bufsize;
    d->open_output_stream = d_open_out; d->close_output_stream = d_close_out;
    d->open_input_stream = d_open_in; d->close_input_stream = d_close_in;
    d->dump = d_dump;
    *dev = &d->common;
    LOGI("iPhone 4 audio HAL opened");
    return 0;
}

static struct hw_module_methods_t hal_methods = { .open = hal_open };

__attribute__((visibility("default")))
struct hw_module_t HMI = {
    .tag = TAG('H','W','M','T'),
    .version_major = 1, .version_minor = 0,
    .id = "audio",
    .name = "iPhone 4 CS42L61 audio HAL",
    .author = "iphone-4-android",
    .methods = &hal_methods,
};
