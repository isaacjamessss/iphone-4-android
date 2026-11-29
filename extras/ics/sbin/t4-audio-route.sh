#!/sbin/busybox sh
# iPhone 4 sound bring-up: codec CS42L61 (iOS 6.1.3-captured register tables, verified) + I2S0
# (A4 master, NCO0 1.4112 MHz, TXCON 0x03000001 = one packed L<<16|R word per 44.1 kHz frame).
# Route: speaker by default (amp pin GPIO 0x284 high); headphones on request. No jack detect yet (Mikey CD3282 TODO).
# Usage: t4-audio-init.sh [hp|spk|auto]   (default auto). Recipe: docs/SESSION-2026-11-28-SOUND.md
B="TXCON=03000001 MCLK=1411200 R0AV=10 IOSREGS=1 PROBE6F=1 INITONLY=1"
T=/sbin/t4-beep
route=${1:-spk}   # spk (boot default) | hp. ("auto" reads GPIO 0x2c = baseband reset_det, NOT the jack - do not use)
if [ "$route" = auto ]; then   # headphone jack sense = GPIO 0x2c bit0 (1 = plugged)
    g=$(PEEK=bfa0002c:1 $T | /sbin/busybox cut -d" " -f2)
    case "$g" in *1) route=hp;; *) route=spk;; esac
    echo "jack gpio 0x2c=$g -> $route" > /dev/t4-audio-init.log
fi
if [ "$route" = spk ]; then
    # Speaker amp only starts reliably if it is enabled WHILE audio streams (12/12 vs 2/8 all-at-once):
    # load the speaker table with speaker power/mixer off, stream silence, then 07=ce, 0.5 s, 67=00, 0.2 s.
    /sbin/busybox env $B SPK=1 SPKDEFER=1 SPKMUTE=213 $T > /dev/t4-audio-init.log 2>&1
    /sbin/busybox dd if=/dev/zero bs=4096 count=48 of=/dev/t4audio 2>/dev/null &
    /sbin/busybox usleep 150000
    WREG=07=ce,d500,67=00,d200 RDREG=07,67,6f $T >> /dev/t4-audio-init.log 2>&1
    wait
else
    /sbin/busybox env $B SPKMUTE=212 $T > /dev/t4-audio-init.log 2>&1
fi
echo "$route" > /dev/t4-audio-route
