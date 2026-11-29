#!/usr/bin/env bash
# Boot Android or Linux on an iPhone 4 CDMA (n92ap). Everything is RAM-only:
# nothing is ever written to the phone's NAND; a hard reset returns to iOS.
#
# 1. Put the phone in DFU: hold power+home 10 s, release power, keep holding home ~10 s (screen stays black).
# 2. Run:  ./boot.sh [mode]
#
#   ./boot.sh          Android 4.0.2 ICS (default): sound (speaker + headphones), Wi-Fi, brightness, screen off
#   ./boot.sh kk       Android 4.4.2 KitKat (work in progress: no sound or Wi-Fi yet). Downloads its image on first use.
#   ./boot.sh gb       Android 2.3.7 Gingerbread: Wi-Fi, brightness, screen off, no sound
#   ./boot.sh ml       Mainline Linux 6.17 bring-up: kernel log on screen, shell over USB (picocom /dev/ttyACM0)
#   ./boot.sh lowres|quiet|colour   old T4-kernel debug builds
#   add "slow"         use the stock archeYR openiboot instead of openiboot-dma
#
# Each stub.bin carries the size of ITS initrd - keep pairs together.
set -e
cd "$(dirname "$0")"
[ "$EUID" -eq 0 ] || exec sudo "$0" "$@"

MODE=ics; OIB=boot/openiboot-dma.img3; export OIB_BIG=1
for a in "$@"; do case $a in
    slow) OIB=boot/openiboot-archeyr.img3; export OIB_BIG=0 ;;
    *) MODE=$a ;;
esac; done

KZ=zImage; KA=0x44000000; IA=0x09000000; KC=kcaves.bin
case "$MODE" in
    ics)    K=boot/audio;  I=boot/initrd-ics.bin;  STUB=boot/ics/stub.bin ;;
    kk)     K=boot/kk;     I=boot/initrd-kk.bin;   IA=0x10000000
            [ -f "$I" ] || curl -L -o "$I" https://github.com/isaacjamessss/iphone-4-android/releases/download/kk4/initrd-kk.bin ;;
    gb|wifi) K=boot/wifi;  I=boot/initrd-wifi.bin ;;
    ml)     K=boot/mainline; I=boot/initrd-ml.bin; KZ=zImage-dtb; KA=0x02000000; KC= ;;
    lowres) K=boot/lowres; I=boot/initrd-touch5-lowres.bin ;;
    quiet)  K=boot/quiet;  I=boot/t4-initrd.bin ;;
    colour|color) K=boot;  I=boot/t4-initrd.bin ;;
    *) echo "usage: $0 [ics|kk|gb|ml|lowres|quiet|colour] [slow]"; exit 1 ;;
esac

if ! lsusb | grep -q 0525:1280; then
    echo "waiting for DFU mode (05ac:1227)..."
    until lsusb | grep -q 05ac:1227; do sleep 1; done
    tools/a4boot boot/limera1n.payload boot/iBSS.n92ap-pwn.img3 reset
    sleep 3
    python3 tools/dfu-upload.py "$OIB"
    for i in $(seq 40); do lsusb | grep -q 0525:1280 && break; sleep 0.5; done
    sleep 1
fi

# Upload kernel, initrd, (checkpoint blob) and boot stub, then jump to the stub.
# A "Segmentation fault" right after "sending: go" is harmless: the phone already jumped.
exec python3 tools/oibsend.py boot \
    $K/$KZ $KA  $I $IA  ${KC:+$K/$KC 0x00e00000} \
    ${STUB:-$K/stub.bin} 0x04200000 \
    --go "go 0x04200000"
