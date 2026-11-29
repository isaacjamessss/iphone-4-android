/* rt.h: freestanding runtime for static iOS 6 armv7 tools (raw BSD syscalls + Mach traps + MIG vm calls). */
typedef unsigned int u32; typedef unsigned char u8; typedef int i32;
static i32 sc(i32 n, i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g) {
    register i32 r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r3 asm("r3") = d, r4 asm("r4") = e, r5 asm("r5") = f, r6 asm("r6") = g, r12 asm("r12") = n;
    asm volatile("svc #0x80" : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r12) : : "memory", "cc", "lr", "r7", "r8", "r9"); return r0; }
#define WRITE(fd, b, n) sc(4, fd, (i32)(b), n, 0, 0, 0, 0)
#define EXIT(c) sc(1, c, 0, 0, 0, 0, 0, 0)
#define OPEN(p, f, m) sc(5, (i32)(p), f, m, 0, 0, 0, 0)
#define CLOSE(fd) sc(6, fd, 0, 0, 0, 0, 0, 0)
static void *memset(void *d, int c, u32 n) { u8 *p = d; while (n--) *p++ = c; return d; }
static void *memcpy(void *d, const void *s, u32 n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void puts1(const char *s) { WRITE(1, s, slen(s)); }
static void hex(u32 v) { char b[9]; for (int i = 7; i >= 0; i--, v >>= 4) b[i] = "0123456789abcdef"[v & 15]; b[8] = 0; puts1(b); }
static void dec(u32 v) { char b[12]; int i = 11; b[i] = 0; do { b[--i] = '0' + v % 10; v /= 10; } while (v); puts1(b + i); }
static u32 xtou(const char *s) { u32 v = 0; if (s[0] == '0' && (s[1] | 32) == 'x') s += 2;
    for (; *s; s++) { int c = *s | 32; v = v * 16 + (c >= 'a' ? c - 'a' + 10 : c - '0'); } return v; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
/* Mach */
#define mach_task_self() sc(-28, 0, 0, 0, 0, 0, 0, 0)
#define mach_reply_port() sc(-26, 0, 0, 0, 0, 0, 0, 0)
static u32 kt, rp; static int getenv_dbg = 0;
static i32 task_for_pid(u32 t, i32 pid, u32 *out) { return sc(-45, t, pid, (i32)out, 0, 0, 0, 0); }
static i32 mach_msg(void *m, i32 opt, u32 ssz, u32 rsz, u32 rname) { return sc(-31, (i32)m, opt, ssz, rsz, rname, 0, 0); }
struct hdr { u32 bits, size, remote, local, voucher; i32 id; };
static const u8 NDR[8] = { 0, 0, 0, 0, 1, 0, 0, 0 };
static i32 vm_read_overwrite(u32 task, u32 addr, u32 size, u32 data, u32 *outsize) {
    struct { struct hdr h; u8 ndr[8]; u32 addr, size, data; u32 pad[8]; } m;
    memset(&m, 0, sizeof m); m.h.bits = 19 | (21 << 8); m.h.size = 44; m.h.remote = task; m.h.local = rp; m.h.id = 3809;
    memcpy(m.ndr, NDR, 8); m.addr = addr; m.size = size; m.data = data;
    i32 r = mach_msg(&m, 3, 44, sizeof m, rp); if (r) return r;
    u32 *w = (u32 *)&m; if (outsize) *outsize = w[9]; return (i32)w[8];
}
static i32 vm_write(u32 task, u32 addr, u32 data, u32 cnt) {
    struct { struct hdr h; u32 count; u32 ool_addr, ool_size, ool_bits; u8 ndr[8]; u32 addr, cnt; u32 pad[4]; } m;   /* 32-bit: size before bitfields */
    memset(&m, 0, sizeof m); m.h.bits = 0x80000000u | 19 | (21 << 8); m.h.size = 56; m.h.remote = task; m.h.local = rp; m.h.id = 3807;
    m.count = 1; m.ool_addr = data; m.ool_bits = (1 << 8) | (1 << 24); m.ool_size = cnt; memcpy(m.ndr, NDR, 8); m.addr = addr; m.cnt = cnt;
    i32 r = mach_msg(&m, 3, 56, sizeof m, rp); if (r) return r;
    return (i32)((u32 *)&m)[8];
}
/* vm_region (id 3800, flavor VM_REGION_BASIC_INFO=10, count 9): metadata only, never touches the memory */
static i32 vm_region(u32 task, u32 *addr, u32 *size, u32 *prot) {
    struct { struct hdr h; u8 ndr[8]; u32 addr, flavor, cnt; u32 pad[40]; } m;
    memset(&m, 0, sizeof m); m.h.bits = 19 | (21 << 8); m.h.size = 44; m.h.remote = task; m.h.local = rp; m.h.id = 3800;
    memcpy(m.ndr, NDR, 8); m.addr = *addr; m.flavor = 10; m.cnt = 9;
    i32 r = mach_msg(&m, 3, 44, sizeof m, rp); if (r) return r;
    u32 *w = (u32 *)&m;
    if (getenv_dbg) { for (int i = 0; i < 20; i++) { hex(w[i]); puts1(i % 8 == 7 ? "\n" : " "); } puts1("\n"); }
    if (!(w[0] & 0x80000000u)) return (i32)w[8];            /* simple reply = error RetCode */
    /* complex: hdr(6) body(1) port desc(3) NDR(2) addr size infoCnt info[9] */
    *addr = w[12]; *size = w[13]; if (prot) *prot = w[15]; return 0;
}
static int kr(u32 a, void *b, u32 n) { u32 got = 0; return vm_read_overwrite(kt, a, n, (u32)b, &got) ? -1 : (int)got; }
static u32 kr32(u32 a) { u32 v = 0xdeadbeef; kr(a, &v, 4); return v; }
static int kw32(u32 a, u32 v) { return vm_write(kt, a, (u32)&v, 4); }
static int rt_init(void) { rp = mach_reply_port(); i32 r = task_for_pid(mach_task_self(), 0, &kt);
    if (r || !kt) { puts1("task_for_pid(0) failed "); hex(r); puts1("\n"); return -1; } return 0; }
#define START(fn) __attribute__((section(".text.start"), naked)) void _start(void) { asm("ldr r0, [sp]\n add r1, sp, #4\n bl " #fn "\n bl exitc\n1: b 1b"); } \
    void exitc(int c) { EXIT(c); }
