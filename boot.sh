#!/usr/bin/env bash
# Boot Android 2.3.7 or 4.0.2 on an iPhone 4 CDMA (n92ap). Everything is RAM-only:
# nothing is ever written to the phone's NAND; a hard reset returns to iOS.
#
#   DFU mode -> limera1n + patched iBSS -> openiboot -> kernel + initrd
#
# Put the phone in DFU (hold power+home 10 s, release power, keep holding
# home until the screen stays black), then run:  ./boot.sh [mode]
# If openiboot is already running (USB 0525:1280) the DFU steps are skipped.
#
#   ./boot.sh          Wi-Fi build (default): source kernel, 512 MB RAM, Wi-Fi,
#                      screen off on power, brightness slider   (boot/wifi + initrd-wifi)
#   ./boot.sh ics      Android 4.0.2 (ICS, SDK system image) on the same kernel: Wi-Fi, nav bar,
#                      brightness, screen off, battery %, JIT; no sound   (boot/wifi kernel + boot/ics/stub + initrd-ics)
#   ./boot.sh lowres   older T4 kernel, 320x480 (2x scaled), touch   (boot/lowres + initrd-touch5-lowres)
#   ./boot.sh quiet    640x960, stock T4 initrd, no touch  (boot/quiet)
#   ./boot.sh colour   640x960 with colour checkpoints, for debugging early boot
#   add "slow"         use the stock archeYR openiboot instead of openiboot-dma
#
# Each stub.bin has the size of ITS initrd baked into the ATAGs - keep pairs together.
set -e
cd "$(dirname "$0")"
[ "$EUID" -eq 0 ] || exec sudo "$0" "$@"

MODE=wifi; OIB=boot/openiboot-dma.img3; export OIB_BIG=1
for a in "$@"; do case $a in
    slow) OIB=boot/openiboot-archeyr.img3; export OIB_BIG=0 ;;
    *) MODE=$a ;;
esac; done

case "$MODE" in
    wifi)   K=boot/wifi;   I=boot/initrd-wifi.bin ;;
    ics)    K=boot/wifi;   I=boot/initrd-ics.bin; STUB=boot/ics/stub.bin ;;
    lowres) K=boot/lowres; I=boot/initrd-touch5-lowres.bin ;;
    quiet)  K=boot/quiet;  I=boot/t4-initrd.bin ;;
    colour|color) K=boot;  I=boot/t4-initrd.bin ;;
    *) echo "usage: $0 [wifi|ics|lowres|quiet|colour] [slow]"; exit 1 ;;
esac

if ! lsusb | grep -q 0525:1280; then
    echo "waiting for DFU mode (05ac:1227)..."
    until lsusb | grep -q 05ac:1227; do sleep 1; done
    tools/a4boot boot/limera1n.payload boot/iBSS.n92ap-pwn.img3 reset
    sleep 3
    python3 tools/dfu-upload.py "$OIB"
    # wait for openiboot's USB device instead of a fixed delay
    for i in $(seq 40); do lsusb | grep -q 0525:1280 && break; sleep 0.5; done
    sleep 1
fi

# Upload kernel, initrd, checkpoint blob and boot stub, then jump to the stub.
# openiboot-dma receives straight into place (~30 MB/s, initrd in ~1 s);
# the stock openiboot copies byte by byte (~450 KB/s, ~2 min).
exec python3 tools/oibsend.py boot \
    $K/zImage    0x44000000 \
    $I           0x09000000 \
    $K/kcaves.bin 0x00e00000 \
    ${STUB:-$K/stub.bin} 0x04200000 \
    --go "go 0x04200000"
