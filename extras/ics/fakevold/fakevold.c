/* fakevold: stand-in for vold on the iPhone 4 RAM port (no SD card / block device; /mnt/sdcard is a
 * plain initramfs dir). Answers MountService's socket protocol and reports the volume as mounted (state 4).
 * ICS 4.0: "cmd args\0" -> "code msg\0".  KitKat 4.4 (JB+): "SEQ cmd args\0" -> "code SEQ msg\0";
 * unsolicited broadcasts (6xx) never carry a sequence number.
 * Socket: init's ANDROID_SOCKET_vold, or /dev/socket/vold when run by hand.
 * Build: zig cc -target arm-linux-musleabi -mcpu=cortex_a8 -Os -static -s */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>

#define VOL_LABEL "sdcard"
static const char *VOL_PATH = "/mnt/sdcard";   /* argv[1] overrides (KitKat: /storage/sdcard) */

static int seq = -1;   /* -1 = ICS framing (no sequence numbers) */

static void say(int c, int code, const char *msg) {
    char b[300];
    if (seq >= 0 && code < 600) snprintf(b, sizeof b, "%d %d %s", code, seq, msg);
    else snprintf(b, sizeof b, "%d %s", code, msg);
    write(c, b, strlen(b) + 1);
}

static void handle(int c, char *cmd) {
    char m[200];
    seq = -1;
    if (isdigit((unsigned char)cmd[0])) {   /* KitKat: leading command sequence number */
        seq = atoi(cmd);
        while (*cmd && *cmd != ' ') cmd++;
        while (*cmd == ' ') cmd++;
    }
    if (!strncmp(cmd, "volume list", 11)) {
        snprintf(m, sizeof m, "%s %s 4", VOL_LABEL, VOL_PATH); say(c, 110, m);
        say(c, 200, "Volumes listed.");
    } else if (!strncmp(cmd, "volume shared", 13)) {
        say(c, 212, "ums disabled");
    } else if (!strncmp(cmd, "share status", 12)) {
        say(c, 210, "ums unavailable");
    } else if (!strncmp(cmd, "volume mount", 12)) {
        snprintf(m, sizeof m, "Volume %s %s state changed from 3 (Checking) to 4 (Mounted)", VOL_LABEL, VOL_PATH); say(c, 605, m);
        say(c, 200, "Volume operation succeeded");
    } else if (!strncmp(cmd, "asec list", 9) || !strncmp(cmd, "obb list", 8)) {
        say(c, 200, "listed");
    } else if (!strncmp(cmd, "storage users", 13)) {
        say(c, 200, "Storage list completed");
    } else if (!strncmp(cmd, "cryptfs", 7)) {
        say(c, 200, "0");
    } else if (!strncmp(cmd, "asec ", 5) || !strncmp(cmd, "obb ", 4)) {
        say(c, 405, "Not supported on this device");
    } else {
        say(c, 200, "Command succeeded");
    }
}

int main(int argc, char **argv) {
    if (argc > 1) VOL_PATH = argv[1];
    int ls = -1; const char *e = getenv("ANDROID_SOCKET_vold");
    if (e) ls = atoi(e);
    else {
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        strcpy(a.sun_path, "/dev/socket/vold");
        unlink(a.sun_path);
        ls = socket(AF_UNIX, SOCK_STREAM, 0);
        if (ls < 0 || bind(ls, (struct sockaddr *)&a, sizeof a) < 0) { perror("bind"); return 1; }
        chown(a.sun_path, 0, 1009); chmod(a.sun_path, 0660);
    }
    if (listen(ls, 4) < 0) { perror("listen"); return 1; }
    for (;;) {
        int c = accept(ls, 0, 0);
        if (c < 0) continue;
        char buf[1024]; int n = 0, r;
        while ((r = read(c, buf + n, sizeof buf - 1 - n)) > 0) {
            n += r;
            for (;;) {
                int i = 0; while (i < n && buf[i] && buf[i] != '\n') i++;
                if (i == n) break;
                buf[i] = 0; if (i) handle(c, buf);
                memmove(buf, buf + i + 1, n - i - 1); n -= i + 1;
            }
            if (n >= (int)sizeof buf - 1) n = 0;
        }
        close(c);
    }
}
