/* t4-uevent: broadcast a fake kernel uevent so Android's UEventObserver
 * (BatteryService watches "SUBSYSTEM=power_supply") re-reads the fake
 * /sys/class/power_supply files. Root (CAP_NET_ADMIN) required.
 * usage: t4-uevent ACTION@DEVPATH KEY=VAL...
 * Build: zig cc -target arm-linux-musleabi -mcpu=cortex_a8 -O2 -static -s */
#include <linux/netlink.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    char buf[2048]; size_t n = 0;
    if (argc < 2) { fprintf(stderr, "usage: t4-uevent action@devpath [KEY=VAL]...\n"); return 2; }
    for (int i = 1; i < argc; i++) {
        size_t l = strlen(argv[i]) + 1;
        if (n + l > sizeof(buf)) return 1;
        memcpy(buf + n, argv[i], l); n += l;
    }
    int s = socket(AF_NETLINK, SOCK_DGRAM, NETLINK_KOBJECT_UEVENT);
    if (s < 0) { perror("socket"); return 1; }
    struct sockaddr_nl dst = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    if (sendto(s, buf, n, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0) { perror("sendto"); return 1; }
    close(s);
    return 0;
}
