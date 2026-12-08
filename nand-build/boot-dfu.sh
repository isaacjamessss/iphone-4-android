#!/usr/bin/env bash
# boot-dfu.sh -- NAND build: boot Linux/Android on the iPhone 4 (n92ap) from DFU mode.
#
#   ./boot-dfu.sh          Android 4.0 ICS from the phone's own NAND (needs install-nand.sh done first)
#   ./boot-dfu.sh probe    NAND probe kernel + the RAM-only ICS from ../boot (used by install-nand.sh lwvm)
#
# Put the phone in DFU first: hold power+home 10 s, release power, keep holding home ~10 s (screen black).
# Shared DFU pieces (limera1n, pwned iBSS, openiboot, upload tools) come from the main build in ../boot, ../tools.
set -e
cd "$(dirname "$0")"; H=$PWD; TOP=$(dirname "$H")
[ "$EUID" -eq 0 ] || exec sudo "$0" "$@"
MODE=${1:-flash}
KZ=$H/kernel/zImage; KC=$H/kernel/kcaves.bin
case "$MODE" in
    flash) I=$H/ramdisk/initrd-icsflash.bin; STUB=$H/ramdisk/stub-dfu.bin ;;
    probe) I=$TOP/boot/initrd-ics.bin;       STUB=$TOP/boot/ics/stub.bin ;;
    *) echo "usage: $0 [flash|probe]"; exit 1 ;;
esac
for f in "$KZ" "$KC" "$I" "$STUB" "$TOP/boot/openiboot-dma.img3" "$TOP/boot/iBSS.n92ap-pwn.img3" "$TOP/boot/limera1n.payload"; do
    [ -f "$f" ] || { echo "missing $f"; exit 1; }
done
export OIB_BIG=1
if ! lsusb | grep -q 0525:1280; then
    echo "waiting for DFU mode (05ac:1227)..."; until lsusb | grep -q 05ac:1227; do sleep 1; done
    (cd "$TOP" && ./tools/a4boot boot/limera1n.payload boot/iBSS.n92ap-pwn.img3 reset)
    sleep 3; python3 "$TOP/tools/dfu-upload.py" "$TOP/boot/openiboot-dma.img3"
    for i in $(seq 40); do lsusb | grep -q 0525:1280 && break; sleep 0.5; done; sleep 1
fi
echo "uploading kernel + ramdisk ($MODE)"
python3 "$TOP/tools/oibsend.py" boot "$KZ" 0x44000000 "$I" 0x09000000 \
    "$KC" 0x00e00000 "$STUB" 0x04200000 --go "go 0x04200000" || true   # a segfault after "go" is harmless
echo "started.  Android takes ~1-2 minutes; adb works once it is up."
