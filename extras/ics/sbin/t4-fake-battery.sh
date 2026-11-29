#!/bin/sh
# ICS BatteryService JNI refuses to register without /sys/class/power_supply
# (system_server dies: UnsatisfiedLinkError native_update). No battery driver
# yet -> tmpfs over /sys/class, real class dirs bound back, fake AC + battery.
bb=/sbin/busybox
[ -d /sys/class/power_supply ] && exit 0
[ -d /dev/sysreal/class ] || exit 1
"$bb" mount -t tmpfs -o mode=755 tmpfs /sys/class || exit 1
for d in $("$bb" ls /dev/sysreal/class); do
    "$bb" mkdir /sys/class/$d && "$bb" mount -o bind /dev/sysreal/class/$d /sys/class/$d
done
P=/sys/class/power_supply
"$bb" mkdir -p $P/ac $P/battery
echo Mains > $P/ac/type; echo 0 > $P/ac/online
"$bb" mkdir -p $P/usb; echo USB > $P/usb/type; echo 1 > $P/usb/online
cd $P/battery
echo Battery > type; echo Full > status; echo Good > health; echo 1 > present
echo 100 > capacity; echo 4100000 > voltage_now; echo 250 > temp; echo Li-ion > technology
"$bb" chmod -R a+r $P
echo '<5>T4_FAKE_BATTERY: /sys/class/power_supply ac+battery (100%, AC) installed'
