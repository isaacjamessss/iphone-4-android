#!/system/bin/sh
# fakevold answers "mounted" at once; if MountService hears that before it is registered as "mount",
# PackageManager's ASEC scan NPEs and system_server dies (2026-12-07, NAND boot).  Wait for it first.
n=0
while ! /system/bin/service list 2>/dev/null | /sbin/busybox grep -q '[[:space:]]mount: '; do
    n=$((n+1)); /sbin/busybox test $n -gt 120 && break
    /sbin/busybox sleep 1
done
/sbin/busybox sleep 2
exec /sbin/fakevold "$@"
