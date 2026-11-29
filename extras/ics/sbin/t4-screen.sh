#!/system/bin/sh
# ICS /system/bin/sh has no [ / test: re-run under busybox ash.
case "$T4BB" in "") T4BB=1 exec /sbin/busybox sh "$0" "$@";; esac
# Screen off/on: follow PowerManager's "set_screen_state N" log lines and switch
# the backlight via PMU reg 0x68 (0 = off, 0x15 = on; level regs 0x66/0x67 untouched).
logcat -v raw -s power:I | while read l; do
    case "$l" in
        *"set_screen_state 0"*) /sbin/pmutool w 0x68 0 >/dev/null;;
        *"set_screen_state 1"*) /sbin/pmutool w 0x68 0x15 >/dev/null;;
    esac
done
