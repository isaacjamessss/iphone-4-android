/* codecdump: on jailbroken iOS 6 (tfp0), map I2C0 (+ optional I2S0/PMGR/GPIO) into this process by
 * inserting PTEs into our own L2 table, then dump CS42L61 codec registers 0x00..0x7f.
 * RAM linear map: VA = PA + 0x4b800000 (iOS 6.1.3, this boot's slide). */
#include "rt.h"
int cmain(int c, char **v);
START(cmain)
#define LIN 0x4b800000u
static u32 mypte_va[4], mypte_old[4], nmap;   /* kernel-linear VAs of the PTEs we modified */
static u32 find_my_l2(u32 *l2pa) {   /* returns PA of the L2 table covering VA 0..1MB of THIS process */
    static u8 mine[64], page[64]; memcpy(mine, (void *)0xF000, 64);   /* our own Mach-O header page */
    for (u32 va = 0x8b800000; va < 0xab0f4000; va += 0x1000) {
        u32 e = 0; if (kr(va, &e, 4) != 4 || (e & 3) != 1) continue;
        u32 t = e & 0xfffffc00; if (t < 0x40000000 || t >= 0x5f8f4000) continue;
        u32 pte = 0; if (kr(t + LIN + 0xF * 4, &pte, 4) != 4 || !(pte & 2)) continue;
        u32 p = pte & 0xfffff000; if (p < 0x40000000 || p >= 0x5f8f4000) continue;
        if (kr(p + LIN, page, 64) != 64) continue;
        int same = 1; for (int i = 0; i < 64; i++) if (page[i] != mine[i]) { same = 0; break; }
        if (!same) continue;
        u32 pte2 = 0; kr(t + LIN + 0x10 * 4, &pte2, 4);   /* also check code page */
        if (kr((pte2 & 0xfffff000) + LIN, page, 64) != 64) continue;
        for (int i = 0; i < 64; i++) if (page[i] != ((u8 *)0x10000)[i]) { same = 0; break; }
        if (!same) continue;
        puts1("my L1 at "); hex(va); puts1(" L2 pa "); hex(t); puts1("\n"); *l2pa = t; return 1;
    }
    return 0;
}
static volatile u32 *mapdev(u32 l2pa, u32 slot, u32 pa) {   /* user VA = slot<<12 (slot in 0x80..0xff) */
    u32 pva = l2pa + LIN + slot * 4, old = 0; kr(pva, &old, 4);
    if (old) { puts1("slot busy\n"); return 0; }
    { i32 e = kw32(pva, (pa & 0xfffff000) | 0x833); if (e) { puts1("pte write fail "); hex(e); puts1(" at "); hex(pva); puts1("\n");
        u32 t = 0xdeadbeef; i32 e2 = kw32(0x8bad2000 + 0x100, kr32(0x8bad2000 + 0x100)); puts1("test write kernel __DATA: "); hex(e2); puts1("\n"); (void)t; return 0; } }   /* small page, XN, AP=11 user RW, nG, device (TEX=0 C=0 B=0) */
    mypte_va[nmap] = pva; mypte_old[nmap++] = 0;
    return (volatile u32 *)(slot << 12);
}
static void unmap_all(void) { for (u32 i = 0; i < nmap; i++) kw32(mypte_va[i], mypte_old[i]); }
static volatile u32 *i2c;
#define R(b, o) (b)[(o) / 4]
static void spin(u32 n) { for (volatile u32 i = 0; i < n; i++) ; }
static int xfer(int w, u8 addr8, u8 reg, u8 *buf, int len) {
    R(i2c, 0x0C) = R(i2c, 0x0C); R(i2c, 0x00) = addr8 >> 1; R(i2c, 0x14) = 0;
    R(i2c, 0x10) = reg; R(i2c, 0x18) = len;
    if (w) for (int i = 0; i < len; i++) R(i2c, 0x20) = buf[i];
    R(i2c, 0x24) = (w ? 1 : 0) | 4;
    u32 st = 0; for (int t = 0; t < 200000 && !(st = R(i2c, 0x0C)); t++) ;
    if (!st || (st & 0x20)) { R(i2c, 0x0C) = st; return -1; }
    if (!w) for (int i = 0; i < len; i++) buf[i] = R(i2c, 0x20);
    R(i2c, 0x0C) = st; return 0;
}
int cmain(int c, char **v) {
    if (rt_init()) return 1;
    u32 l2; if (!find_my_l2(&l2)) { puts1("own page table not found\n"); return 1; }
    if (c > 1 && seq(v[1], "soc")) {   /* read-only: I2S0, PMGR (NCO), GPIO pads - no bus transfers */
        volatile u32 *s0 = mapdev(l2, 0xC1, 0x84500000), *pm = mapdev(l2, 0xC2, 0xBF100000), *gp = mapdev(l2, 0xC3, 0xBFA00000), *ck = mapdev(l2, 0xC4, 0xBF101000);
        if (!s0 || !pm || !gp || !ck) { unmap_all(); return 1; }
        puts1("I2S0 +400.."); for (int o = 0x400; o < 0x450; o += 4) { puts1(" "); hex(R(s0, o)); } puts1("\n+800.."); for (int o = 0x800; o < 0x820; o += 4) { puts1(" "); hex(R(s0, o)); }
        puts1("\nPMGR +000.."); for (int o = 0; o < 0x80; o += 4) { puts1(" "); hex(R(pm, o)); }
        puts1("\nNCO +100.."); for (int o = 0x100; o < 0x150; o += 4) { puts1(" "); hex(R(pm, o)); }
        puts1("\nGATES 0x10.."); for (int o = 0x10; o < 0x130; o += 4) { puts1(" "); hex(R(ck, o)); }
        puts1("\nGPIO 0x100.."); for (int o = 0x100; o < 0x170; o += 4) { puts1(" "); hex(R(gp, o)); }
        puts1("\nGPIO 0x270.."); for (int o = 0x270; o < 0x2a0; o += 4) { puts1(" "); hex(R(gp, o)); }
        puts1("\nGPIO 0x30..40 "); for (int o = 0x30; o < 0x44; o += 4) { puts1(" "); hex(R(gp, o)); }
        puts1("\n"); unmap_all(); return 0;
    }
    i2c = mapdev(l2, 0xC0, 0x83200000); if (!i2c) { unmap_all(); return 1; }
    volatile u32 *i2s = mapdev(l2, 0xC1, 0x84500000);
    puts1("i2c regs: "); for (int o = 0; o < 0x28; o += 4) { hex(R(i2c, o)); puts1(" "); } puts1("\n");
    if (c > 1 && seq(v[1], "maponly")) { unmap_all(); return 0; }
    int rounds = c > 1 ? xtou(v[1]) : 1;
    for (int k = 0; k < rounds; k++) {
        puts1("codec:");
        for (int r = 0; r < 0x80; r++) { u8 b = 0; int e = -1; for (int t = 0; t < 4 && e; t++) { e = xfer(0, 0x94, r, &b, 1); if (e) spin(20000); }
            if (!(r & 15)) { puts1("\n"); hex(r); puts1(":"); } puts1(" "); if (e) puts1("--"); else { char h[3] = { "0123456789abcdef"[b >> 4], "0123456789abcdef"[b & 15], 0 }; puts1(h); } }
        puts1("\n");
        if (i2s) { puts1("i2s0:"); for (int o = 0x400; o < 0x450; o += 4) { hex(R(i2s, o)); puts1(" "); } puts1(" +810 "); hex(R(i2s, 0x810)); puts1("\n"); }
    }
    unmap_all(); puts1("unmapped\n"); return 0;
}
