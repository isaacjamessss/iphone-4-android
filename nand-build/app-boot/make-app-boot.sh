#!/usr/bin/env bash
# make-app-boot.sh -- build the files the Ip4Boot app needs, from Apple's own iOS 6.1.3 firmware.
# No Apple file is stored in this repo: this downloads 4 small members of the iPhone3,3 10B329 IPSW
# straight from Apple (HTTP range requests, ~8 MB, not the 936 MB IPSW), decrypts them with the
# published 10B329 keys, removes iBEC's signature checks and adds the Linux-boot patches.
#
# Output (out/):
#   iBEC.upgrade   patched iBEC that kloader starts from iOS      -> /var/root/ip4/iBEC.upgrade
#   kernelcache    Linux (../kernel/zImage) in an iBoot container -> /kernelcache  (iOS System root)
#   ramdisk        ../ramdisk/initrd-icsflash.bin                 -> /ramdisk
#   devicetree     Apple's DeviceTree (iBEC needs one)            -> /devicetree
#   applelogo      Apple's boot logo  (iBEC shows it)             -> /applelogo
# Install them with ../app/install-app.sh.
#
# Needs: python3 with `cryptography`, clang + llvm-objcopy (assembles relocator.S), curl.
# IPSW=/path/to/iPhone3,3_6.1.3_10B329_Restore.ipsw uses a local IPSW instead of downloading.
set -euo pipefail
cd "$(dirname "$0")"; H=$PWD; B=$(dirname "$H")
URL=https://secure-appldnld.apple.com/iOS6.1/091-2351.20130319.Fe431/iPhone3,3_6.1.3_10B329_Restore.ipsw
W=$H/work/ipsw; O=$H/out; mkdir -p "$W" "$O"
MEMBERS=('iBEC\.n92ap\.RELEASE\.dfu$' 'DeviceTree\.n92ap\.img3$' 'applelogo@2x\.s5l8930x\.img3$' 'kernelcache\.release\.n92$')

if [ ! -f "$W/kernelcache.release.n92" ]; then
    if [ -n "${IPSW:-}" ]; then
        echo "== extracting from $IPSW"
        unzip -o -j -q "$IPSW" 'Firmware/dfu/iBEC.n92ap.RELEASE.dfu' 'Firmware/all_flash/*/DeviceTree.n92ap.img3' \
            'Firmware/all_flash/*/applelogo@2x.s5l8930x.img3' 'kernelcache.release.n92' -d "$W"
    else
        echo "== downloading 4 files from Apple's iOS 6.1.3 (10B329) IPSW"
        python3 -I "$H/pzip.py" "$URL" "$W" "${MEMBERS[@]}"
    fi
fi

echo "== decrypting (published 10B329 keys)"
python3 -I "$H/img3dec.py" "$W/iBEC.n92ap.RELEASE.dfu" da1a960590726a66f23d6418602d6e63 \
    6e8292914a5597610f7d76fdc25ee88ad5240c19591f071f4993cbdefa902019 "$W/iBEC.dec"
python3 -I "$H/img3dec.py" "$W/DeviceTree.n92ap.img3" 1cb06e4050a72fca0b6884f0be6468d4 \
    7c11ffa50c2eb5d5e02712f2698d9245662b91a1da2b0acfe1804df8aec2013e "$W/DeviceTree.dec"
python3 -I "$H/img3dec.py" "$W/applelogo@2x.s5l8930x.img3" 02c61d93a817034d49edb0ad1ef4e77e \
    ac48545272fa0c0bd806d9e9e9f3d923e650f5d114b1f9aeef4dd2da326e680c "$W/applelogo.dec"

echo "== removing iBEC's signature checks (the 8 bytes iBoot32Patcher changes)"
python3 -I - "$W/iBEC.dec" "$W/iBEC.sigpatched" <<'EOF'
import sys
b = bytearray(open(sys.argv[1], "rb").read())
if b[0x200:0x20F] != b"iBEC for n92ap," or not b[0x280:0x290].startswith(b"iBoot-1537.9.55"):
    sys.exit("not the iOS 6.1.3 n92ap iBEC (decryption failed?)")
for off, old, new in [(0x18B58, "fff742fc", "00201860"),   # verify_shsh -> return 0
                      (0x19522, "04f0dbff", "01200120")]:  # debug-enabled
    if b[off:off + 4] != bytes.fromhex(old):
        sys.exit(f"unexpected bytes at {off:#x}")
    b[off:off + 4] = bytes.fromhex(new)
open(sys.argv[2], "wb").write(b)
EOF

echo "== Linux-boot patches (boot from System, display power, no NVRAM writes)"
python3 -I "$H/patch-ibec-upgrade-n92.py" --panel 14=7f,15=3f,16=6e,18=02 "$W/iBEC.sigpatched" "$O/iBEC.upgrade"

echo "== kernelcache / ramdisk / devicetree / applelogo"
python3 -I "$H/make-pcless-n92.py" --stub "$B/ramdisk/stub-app.bin" --zimage "$B/kernel/zImage" \
    --initrd "$B/ramdisk/initrd-icsflash.bin" --ipsw-dir "$W" --out "$O"
echo "done: $O  (next: ../app/install-app.sh)"
