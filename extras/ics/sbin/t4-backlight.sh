#!/system/bin/sh
# ICS /system/bin/sh has no [ / test: re-run under busybox ash.
case "$T4BB" in "") T4BB=1 exec /sbin/busybox sh "$0" "$@";; esac
# Root side of lights.apple.so: read brightness 0..255 from the FIFO and set the
# PMU backlight: level 0..2047 -> 0x66 (level>>3), 0x67 (level&7); 0x68 0x15 on / 0 off.
F=/dev/t4-backlight
[ -p $F ] || busybox mkfifo -m 0660 $F
chown system.system $F
exec 3<>$F   # keep a writer open so reads never see EOF
while read b <&3; do
    case "$b" in ''|*[!0-9]*) continue;; esac
    if [ "$b" -eq 0 ]; then
        /sbin/pmutool w 0x68 0 >/dev/null
    else
        l=$(( 300 + b * 1747 / 255 ))   # floor 300: Android min (20) stays visible
        /sbin/pmutool w 0x66 $(( l >> 3 )) >/dev/null
        /sbin/pmutool w 0x67 $(( l & 7 )) >/dev/null
        /sbin/pmutool w 0x68 0x15 >/dev/null
    fi
done
