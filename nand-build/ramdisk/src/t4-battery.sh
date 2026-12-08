#!/sbin/busybox sh
# Real battery for the fake /sys/class/power_supply (t4-fake-battery.sh):
# PMU 0x8E/0x8D = battery mV (openiboot pmu_get_battery_voltage), 0x07 bit 3 = USB power.
# Capacity = rough Li-ion voltage curve (charging reads high). Every 30 s, then a
# fake power_supply uevent so ICS BatteryService re-reads.
bb=/sbin/busybox; P=/sys/class/power_supply
pct() {  # mV -> %
    v=$1
    for p in "4180 100" "4100 90" "4000 80" "3920 70" "3850 60" "3800 50" "3760 40" "3720 30" "3680 20" "3620 10" "3500 5" "3400 1"; do
        set -- $p; [ $v -ge $1 ] && { echo $2; return; }
    done; echo 0
}
last=""
while :; do
    hi=$(/sbin/pmutool r 0x8e | $bb sed 's/.*= //'); lo=$(/sbin/pmutool r 0x8d | $bb sed 's/.*= //')
    ps=$(/sbin/pmutool r 0x07 | $bb sed 's/.*= //')
    if [ -n "$hi" ] && [ -n "$lo" ] && [ -n "$ps" ]; then
        mv=$(( (hi << 8) | lo )); usb=$(( (ps >> 3) & 1 )); c=$(pct $mv)
        # implausible ADC reading (2.4 V after a PMU reset, or a corrupted I2C read): keep the last
        # good value -- 0 % makes ICS shut the phone down (2026-12-07)
        if [ $mv -lt 3300 ] || [ $mv -gt 4400 ]; then c=${good:-80}; mv=${goodmv:-3900}; else good=$c; goodmv=$mv; fi
        if [ $usb = 1 ]; then st=Charging; [ $c -ge 100 ] && st=Full; else st=Discharging; fi
        echo $usb > $P/usb/online; echo 0 > $P/ac/online
        echo $c > $P/battery/capacity; echo $(( mv * 1000 )) > $P/battery/voltage_now; echo $st > $P/battery/status
        cur="$c $st $usb"
        if [ "$cur" != "$last" ]; then
            /sbin/t4-uevent change@/class/power_supply/battery ACTION=change DEVPATH=/class/power_supply/battery SUBSYSTEM=power_supply POWER_SUPPLY_NAME=battery
            last=$cur
        fi
    fi
    $bb sleep 30
done
