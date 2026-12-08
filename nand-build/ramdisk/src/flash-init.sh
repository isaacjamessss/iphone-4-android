#!/sbin/busybox sh
# /init of the flash-boot ramdisk (iPhone 4, 2026-12-06): Android /system and /data from the NAND
# (LwVM partitions LinuxSystem + Linux through t4ftl), then the original wrapper (/init.ram -> /android-init).
B=/sbin/busybox
SYS=${T4_SYSTEM:-system-ics5.sfs}
$B mknod /dev/kmsg c 1 11 2>/dev/null
log() { echo "<3>t4flash: $*" > /dev/kmsg; }
$B mount -t proc proc /proc
$B mount -t sysfs sysfs /sys
$B mount -t debugfs none /sys/kernel/debug
D=/sys/kernel/debug/t4nand
echo 1 > $D/start; echo 1 > $D/rescan
echo 1 > /sys/module/blk_dev_apple/parameters/apple_flash_allow_write
echo 1 > /sys/module/t4ftl/parameters/writes
if echo attach > $D/ftl; then log "attached: $($B cat $D/ftl)"; else log "ATTACH FAILED"; fi
for n in t4sys t4data; do
    [ -e /sys/block/$n/dev ] && $B mknod /dev/$n b $($B cut -d: -f1 /sys/block/$n/dev) $($B cut -d: -f2 /sys/block/$n/dev)
done
$B mknod /dev/loop0 b 7 0
$B mkdir -p /t4sys
if $B mount -t ext4 -o ro /dev/t4sys /t4sys && $B mount -t squashfs -o ro,loop=/dev/loop0 /t4sys/$SYS /system; then
    log "/system = $SYS from NAND"
    # button map: held Power = POWER (power menu), not the 2.x MENU (/system is read-only)
    # (a file bind from the initramfs is refused: copy the directory to a tmpfs and bind that)
    $B mkdir -p /t4kl && $B mount -t tmpfs -o size=256k,mode=0755 tmpfs /t4kl && \
      $B cp -a /system/usr/keylayout/. /t4kl/ && $B cp /sbin/t4-ram-keys.kl /t4kl/ && \
      $B mount -o bind /t4kl /system/usr/keylayout && log "keylayout: held Power = POWER"
else
    log "/system FAILED ($SYS)"
fi
if $B mount -t ext4 -o noatime,nosuid,nodev /dev/t4data /data; then
    log "/data = NAND (t4data, ext4)"
    # /sdcard on the NAND (no FUSE/vfat in this kernel): /data/media bound onto /mnt/sdcard,
    # else music/downloads vanish at every boot while the media DB in /data keeps them listed
    $B mkdir -p /data/media /mnt/sdcard; $B chown 1000:1015 /data/media; $B chmod 2777 /data/media
    $B mount -o bind /data/media /mnt/sdcard && log "/sdcard = /data/media (NAND)"
    # persistent /data: no stale supplicant sockets from the last boot (the wifi HAL then gets
    # "connection refused" and never scans), and no blank lines piling up in the conf
    $B rm -f /data/system/wpa_supplicant/* /data/misc/wifi/sockets/* 2>/dev/null
    C=/data/misc/wifi/wpa_supplicant.conf
    [ -f $C ] && $B sed -i '/^[[:space:]]*$/d' $C
    # boot log on the NAND (readable from iOS: grep the raw /dev/rdisk0s1s5 for T4BOOTLOG), refreshed
    # every 5 s for 3 min -- how the PC-less (app) boot is debugged without a screen or USB
    ( n=0; while [ $n -lt 36 ]; do { echo "T4BOOTLOG-BEGIN $n"; $B cat /proc/uptime; $B dmesg; \
      echo "T4BOOTLOG-PS"; $B ps; echo "T4BOOTLOG-END $n"; } > /data/t4-bootlog.txt; $B sync; \
      n=$((n+1)); $B sleep 5; done ) &
    # PC-less test boots (cmdline t4pcless): log, then back to iOS by themselves after 90 s
    if $B grep -q t4pcless /proc/cmdline; then
        ( $B sleep 90; { echo "T4BOOTLOG-BEGIN final"; $B cat /proc/uptime; $B dmesg; echo "T4BOOTLOG-END final"; } \
          > /data/t4-bootlog-final.txt; $B sync; $B sleep 2; $B reboot -f ) &
    fi
else
    log "/data FAILED: tmpfs instead"
    $B mount -t tmpfs -o mode=0771,uid=1000,gid=1000,size=128m tmpfs /data
fi
$B umount /sys/kernel/debug; $B umount /sys; $B umount /proc
exec /init.ram
