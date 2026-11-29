/* iokreg: print all IORegistry properties of the first service matching CLASS (default AppleCS42L61Audio).
 * Dynamic: IOKit + CoreFoundation + libSystem through IMP[], bound by dyld. */
typedef unsigned int u32; typedef void *CF;
__attribute__((used)) u32 IMP[16];
enum { I_IOServiceMatching, I_IOServiceGetMatchingService, I_IORegistryEntryCreateCFProperties, I_CFShow, I_printf, I_IOObjectRelease,
       I_IORegistryEntryGetName, I_IOServiceGetMatchingServices, I_IOIteratorNext, I_CFStringCreateWithCString, I_IORegistryEntrySetCFProperty, I_IORegistryEntryCreateCFProperty, I_CFDataGetLength, I_CFDataGetBytePtr };
#define F(i, T) ((T)IMP[i])
int main(int argc, char **argv) {
    const char *cls = argc > 1 ? argv[1] : "AppleCS42L61Audio";
    CF m = F(I_IOServiceMatching, CF (*)(const char *))(cls);
    u32 it = 0; F(I_IOServiceGetMatchingServices, int (*)(u32, CF, u32 *))(0, m, &it);
    u32 s; int n = 0;
    while ((s = F(I_IOIteratorNext, u32 (*)(u32))(it))) {
        char name[128]; name[0] = 0; F(I_IORegistryEntryGetName, int (*)(u32, char *))(s, name);
        F(I_printf, int (*)(const char *, ...))("== %s #%d (%s)\n", cls, n++, name);
        if (argc == 3) {   /* iokreg CLASS KEY: single property (getProperty path) */
            CF k = F(I_CFStringCreateWithCString, CF (*)(CF, const char *, u32))(0, argv[2], 0x08000100);
            CF v = F(I_IORegistryEntryCreateCFProperty, CF (*)(u32, CF, CF, u32))(s, k, 0, 0);
            if (v && argv[2][0] == 'C' && argv[2][5] == 'R') {   /* CodecRegisterData: 16-bit entries from StartIndex 1 */
                int n2 = F(I_CFDataGetLength, int (*)(CF))(v); const unsigned char *b = F(I_CFDataGetBytePtr, const unsigned char *(*)(CF))(v);
                for (int i = 0; i + 1 < n2; i += 2) F(I_printf, int (*)(const char *, ...))("%02x %02x\n", 1 + i / 2, b[i]);
            } else if (v) F(I_CFShow, void (*)(CF))(v); else F(I_printf, int (*)(const char *, ...))("%s: (null)\n", argv[2]);
            continue;
        }
        if (argc > 3) {   /* iokreg CLASS KEY VALUE: setProperty (string) to poke debug hooks */
            CF k = F(I_CFStringCreateWithCString, CF (*)(CF, const char *, u32))(0, argv[2], 0x08000100);
            CF v = F(I_CFStringCreateWithCString, CF (*)(CF, const char *, u32))(0, argv[3], 0x08000100);
            int r = F(I_IORegistryEntrySetCFProperty, int (*)(u32, CF, CF))(s, k, v);
            F(I_printf, int (*)(const char *, ...))("setProperty %s=%s -> %x\n", argv[2], argv[3], r);
        }
        CF props = 0; int r = F(I_IORegistryEntryCreateCFProperties, int (*)(u32, CF *, CF, u32))(s, &props, 0, 0);
        if (!r && props) F(I_CFShow, void (*)(CF))(props); else F(I_printf, int (*)(const char *, ...))("props err %x\n", r);
        F(I_IOObjectRelease, int (*)(u32))(s);
    }
    if (!n) F(I_printf, int (*)(const char *, ...))("no service %s\n", cls);
    return 0;
}
