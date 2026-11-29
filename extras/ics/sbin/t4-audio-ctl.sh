#!/sbin/busybox sh
# Root helper for the "Audio Output" app (sound/app): reads "hp"/"spk" lines from the FIFO /dev/t4-audio-ctl
# (world-writable, so the app needs no root) and runs /sbin/t4-audio-route.sh. Current route: /dev/t4-audio-route.
B=/sbin/busybox; F=/dev/t4-audio-ctl
[ -p $F ] || $B mkfifo $F
$B chmod 666 $F
exec 3<> $F                       # hold both ends open: read blocks instead of hitting EOF
while read -r r <&3; do
    case "$r" in hp|spk) $B sh /sbin/t4-audio-route.sh "$r" ;; esac
done
