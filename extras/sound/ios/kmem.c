#include "rt.h"
int kmain(int c, char **v);
START(kmain)
int kmain(int c, char **v) {
    if (rt_init()) return 1;
    if (c < 2 || seq(v[1], "probe")) {
        puts1("tfp0 port "); hex(kt); puts1("\n");
        u32 a = c > 2 ? xtou(v[2]) : 0x80000000, sz = 0, pr = 0; int i;
        for (i = 0; i < 12; i++) {
            { i32 e = vm_region(kt, &a, &sz, &pr); if (e) { puts1("vm_region err "); hex(e); puts1(" at "); hex(a); puts1("\n"); break; } }
            puts1("region "); hex(a); puts1(" size "); hex(sz); puts1(" prot "); hex(pr); puts1("\n");
            if (0) { u32 m = kr32(a + 0x1000); puts1("  +0x1000 word "); hex(m); puts1("\n"); }
            a += sz;
        }
        return 0;
        puts1("kernel header not found\n"); return 2;
    }
    if (seq(v[1], "self")) {
        u32 me = mach_task_self(), x = 0x12345678, y = 0, got = 0; puts1("self port "); hex(me); puts1("\n");
        i32 e = vm_read_overwrite(me, (u32)&x, 4, (u32)&y, &got); puts1("self read ret "); hex(e); puts1(" val "); hex(y); puts1("\n");
        u32 a = 0x10000, sz = 0, pr = 0; e = vm_region(me, &a, &sz, &pr); puts1("self region ret "); hex(e); puts1(" "); hex(a); puts1(" "); hex(sz); puts1("\n");
        u32 kv = 0; got = 0; e = vm_read_overwrite(kt, 0x80001000, 4, (u32)&kv, &got); puts1("kernel read 80001000 ret "); hex(e); puts1(" val "); hex(kv); puts1("\n");
        return 0;
    }
    if (seq(v[1], "l1scan")) {   /* find L1 tables in the RAM linear map (VA = PA + 0x4b800000) */
        for (u32 va = 0x8b800000; va < 0xab0f4000; va += 0x4000) {
            u32 e[2]; if (kr(va + 0x8b8 * 4, e, 8) != 8) continue;
            if ((e[0] & 3) == 2 && (e[0] >> 20) == 0x400 && (e[1] >> 20) == 0x401) { puts1("L1 (sections) at "); hex(va); puts1(" "); hex(e[0]); puts1("\n"); }
            else if ((e[0] & 3) == 1 && (e[1] & 3) == 1 && e[0] >= 0x40000000 && e[0] < 0x60000000 && e[1] - e[0] == 0x400) { puts1("L1 (coarse) at "); hex(va); puts1(" "); hex(e[0]); puts1(" "); hex(e[1]); puts1("\n"); }
        }
        puts1("l1scan done\n"); return 0;
    }
    if (seq(v[1], "findpa")) {   /* kmem findpa L1VA PA: walk page tables, print VAs mapping PA's page */
        u32 l1 = xtou(v[2]), pa = xtou(v[3]) & ~0xfff; static u32 t[4096], l2[256];
        for (u32 o = 0; o < 0x4000; o += 0x800) if (kr(l1 + o, (u8 *)t + o, 0x800) != 0x800) { puts1("l1 read fail\n"); return 1; }
        for (u32 i = 0; i < 4096; i++) {
            u32 e = t[i];
            if ((e & 3) == 2) { if ((e & 0xfff00000) == (pa & 0xfff00000)) { puts1("section VA "); hex((i << 20) | (pa & 0xfffff)); puts1(" desc "); hex(e); puts1("\n"); } }
            else if ((e & 3) == 1) {
                u32 tpa = e & 0xfffffc00; if (tpa < 0x40000000 || tpa >= 0x5f8f4000) continue;
                if (kr(tpa + 0x4b800000, l2, 0x400) != 0x400) continue;
                for (u32 j = 0; j < 256; j++) { u32 p = l2[j]; if ((p & 2) && (p & 0xfffff000) == pa) { puts1("page VA "); hex((i << 20) | (j << 12)); puts1(" pte "); hex(p); puts1("\n"); } }
            }
        }
        puts1("findpa done\n"); return 0;
    }
    if (seq(v[1], "r")) { u32 a = xtou(v[2]), n = c > 3 ? xtou(v[3]) : 0x40; static u32 b[1024]; if (n > 4096) n = 4096;
        if (kr(a, b, n) < 0) { puts1("read fail\n"); return 1; }
        for (u32 i = 0; i < n / 4; i++) { if (!(i % 4)) { hex(a + i * 4); puts1(": "); } hex(b[i]); puts1(i % 4 == 3 ? "\n" : " "); } puts1("\n"); return 0; }
    if (seq(v[1], "w")) { int r = kw32(xtou(v[2]), xtou(v[3])); puts1(r ? "write fail " : "write ok\n"); if (r) { hex(r); puts1("\n"); } return r != 0; }
    if (seq(v[1], "dump")) { u32 a = xtou(v[2]), n = xtou(v[3]); int fd = OPEN(v[4], 0x601, 0644); static u8 b[0x1000]; u32 bad = 0;
        for (u32 o = 0; o < n; o += 0x800) { if (kr(a + o, b, 0x800) != 0x800) { memset(b, 0, 0x800); bad++; } WRITE(fd, b, 0x800); }
        CLOSE(fd); puts1("dumped, bad pages "); dec(bad); puts1("\n"); return 0; }
    return 1;
}
