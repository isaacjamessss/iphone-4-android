#!/sbin/busybox sh
# ICS wpa_supplicant (2026-12-07): same as /system/bin/wpa_supplicant (conf ctrl_interface fix-up) but runs
# /sbin/wpa_supplicant-ics = 0.6.10 built with -DT4_ICS_STATES (state numbers in ICS order; the stock 0.6
# numbers made ICS stop the driver as soon as the supplicant went INACTIVE). Stale sockets removed first.
C=/data/misc/wifi/wpa_supplicant.conf
if [ -f $C ]; then
    /sbin/busybox sed -i 's|^ctrl_interface=.*|ctrl_interface=DIR=/data/system/wpa_supplicant GROUP=1010|' $C
    /sbin/busybox chown 1000:1010 $C; /sbin/busybox chmod 660 $C
fi
/sbin/busybox rm -f /data/system/wpa_supplicant/* 2>/dev/null
exec /sbin/wpa_supplicant-ics "$@"
