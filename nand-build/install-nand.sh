#!/usr/bin/env bash
# install-nand.sh -- put Android (/system + /data) on an iPhone 4's own NAND, next to iOS 6.1.3.
#
# What it does (each stage stops and tells you what to do next; run them in order):
#   ios-prep   phone in iOS:  checks, installs the iOS tools, BACKS UP the LwVM table, shrinks Data
#              (and System with SYSTEM_MIB=...), builds the new 5-partition LwVM plan
#   lwvm       phone in DFU:  boots the NAND probe kernel, writes the plan (dry run first)
#   fill       phone in iOS:  checks disk0s1s4/s5, builds ext4 images of exactly their size and writes them
#   boot       phone in DFU:  boots Android from the NAND (= ./boot-dfu.sh)
#   app        phone in iOS:  optional -- installs the Ip4Boot app (boot Android from iOS, no computer):
#              runs app-boot/make-app-boot.sh (downloads + patches Apple's iBEC) and app/install-app.sh
#
# Supported: iPhone 4 8 GB (iPhone3,3 = CDMA n92, the only one tested), iOS 6.1.3, jailbroken with root ssh
# (OpenSSH from Cydia).  Anything else is refused: the VFL geometry (2 CE x 4152 blocks) and the LwVM
# numbers below are this phone's.  iOS keeps working; nothing in Data is deleted -- Data's HFS is shrunk
# by iOS itself, its freed space becomes the Linux partitions.  Make an iTunes backup first anyway.
#
# Settings (environment):
#   DATA_MIB=N      size to shrink iOS Data to (default: used + 1024 MiB, rounded up to 8 MiB)
#   SYSTEM_MIB=N    shrink iOS System too; LinuxSystem then uses System's freed space (default: System
#                   untouched, LinuxSystem = 512 MiB of Data's freed space, Linux = the rest)
#   SSH_PORT=2223   local port for iproxy (usbmuxd ssh); you type the root password (default alpine)
#   SYSTEMS="ics5"  which system images (images/system-<v>.sfs) to put on LinuxSystem
set -euo pipefail
cd "$(dirname "$0")"
R=$PWD; N=$R; W=$R/install; mkdir -p "$W"
SFS_URL=https://github.com/isaacjamessss/iphone-4-android/releases/download/nand-1/system-ics5.sfs
STAGE=${1:-help}
SSH_PORT=${SSH_PORT:-2223}
MEDIA=8043577344                    # the 8 GB iPhone 4's LwVM media size
SYSTEMS=${SYSTEMS:-"ics5"}

say() { printf '\n== %s\n' "$*"; }
die() { printf '\nERROR: %s\n' "$*" >&2; exit 1; }

# --- ssh to iOS over USB (one password prompt per stage: ControlMaster) ------------------------
CTL=$W/ssh-ctl
iosh() {
    ssh -p "$SSH_PORT" -o ControlMaster=auto -o ControlPath="$CTL" -o ControlPersist=600 \
        -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
        -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa root@127.0.0.1 "$@"
}
ios_up() {
    command -v iproxy >/dev/null || die "install libimobiledevice (iproxy, ideviceinfo)"
    pgrep -x iproxy >/dev/null || { iproxy "$SSH_PORT" 22 >/dev/null 2>&1 & sleep 1; }
    [ "$(ideviceinfo -k ProductType 2>/dev/null)" = iPhone3,3 ] ||
        die "no iPhone3,3 in iOS on USB (ideviceinfo).  Only the CDMA 8 GB iPhone 4 is supported."
    [ "$(ideviceinfo -k ProductVersion)" = 6.1.3 ] || die "iOS must be 6.1.3"
    say "ssh root@iPhone (type the root password if asked; default 'alpine' -- change it afterwards)"
    iosh true || die "ssh failed: is OpenSSH installed from Cydia?"
}
put_tool() {   # put_tool LOCAL NAME: copy an iOS binary to /var/root/mt and sign it on the phone
    iosh "mkdir -p /var/root/mt && cat > /var/root/mt/$2.new && cd /var/root/mt && ldid -S $2.new && chmod 755 $2.new && mv $2.new $2" < "$1"
}

# --- stages ------------------------------------------------------------------------------------
case "$STAGE" in
ios-prep)
    ios_up
    iosh 'which ldid >/dev/null' || die "install ldid from Cydia"
    say "installing iOS tools (t4-hfs, t4-sparseput, devsize)"
    put_tool "$N/ios-tools/t4-hfs" t4-hfs
    put_tool "$N/ios-tools/t4-sparseput" t4-sparseput
    put_tool "$N/ios-tools/devsize" devsize
    say "backing up the LwVM table + partition headers to $W/backup-ios (KEEP THIS)"
    mkdir -p "$W/backup-ios"
    iosh 'dd if=/dev/rdisk0 bs=65536 count=1 2>/dev/null' > "$W/backup-ios/rdisk0-64k.bin"
    for s in 1 2 3; do iosh "dd if=/dev/rdisk0s1s$s bs=8192 count=1 2>/dev/null" > "$W/backup-ios/s$s-8k.bin"; done
    python3 -I "$N/t4yaftl/t4lwvm.py" show "$W/backup-ios/rdisk0-64k.bin" ||
        die "this phone's LwVM table is not the stock 3-partition one this tool knows"
    iosh 'ls /dev/rdisk0s1s4' >/dev/null 2>&1 && die "disk0s1s4 exists already: this phone is partitioned (go to 'fill')"
    INFO=$(iosh /var/root/mt/t4-hfs info)
    USED=$(sed -n 's/^used_mib=//p' <<<"$INFO"); SIZE=$(sed -n 's/^size_mib=//p' <<<"$INFO")
    DATA_MIB=${DATA_MIB:-$(( (USED + 1024 + 7) / 8 * 8 ))}
    say "iOS Data: ${SIZE} MiB, ${USED} MiB used -> shrink to ${DATA_MIB} MiB"
    iosh "/var/root/mt/t4-hfs plan $DATA_MIB" || die "plan refused (see above): pick another DATA_MIB"
    if [ -n "${SYSTEM_MIB:-}" ]; then
        iosh "/var/root/mt/t4-hfs -s plan $SYSTEM_MIB" || die "System plan refused"
    fi
    read -r -p "Shrink now (iOS does it live, Data stays mounted)? [type yes] " a; [ "$a" = yes ] || exit 1
    iosh "/var/root/mt/t4-hfs resize $DATA_MIB --yes"
    [ -n "${SYSTEM_MIB:-}" ] && iosh "/var/root/mt/t4-hfs -s resize $SYSTEM_MIB --yes"
    iosh 'sync; sync'
    DATB=$(iosh '/var/root/mt/t4-hfs info' | sed -n 's/^total=//p')
    SYSARG=()
    if [ -n "${SYSTEM_MIB:-}" ]; then   # System shrunk: LinuxSystem goes in System's freed space
        SYSB=$(iosh '/var/root/mt/t4-hfs -s info' | sed -n 's/^total=//p'); SYSARG=(--system-bytes $((SYSB * 8192)))
    fi                                  # else: LinuxSystem (512 MiB) + Linux both from Data's freed space
    python3 -I "$N/t4yaftl/t4lwvm.py" plan "$W/backup-ios/rdisk0-64k.bin" "$W/lwvm-plan.bin" \
        "${SYSARG[@]}" --data-bytes $((DATB * 8192))
    say "ios-prep done.  Next: put the phone in DFU (hold power+home 10 s, release power, keep home 10 s),
    then: $0 lwvm"
    ;;
lwvm)
    [ -f "$W/lwvm-plan.bin" ] || die "run ios-prep first"
    say "booting the NAND probe kernel (needs sudo)"
    sudo "$R/boot-dfu.sh" probe
    timeout 200 adb wait-for-device || die "no adb"
    sleep 10
    adb push "$N/t4yaftl/t4yaftl" /data/local/tmp/ >/dev/null
    adb push "$W/lwvm-plan.bin" /data/local/tmp/ >/dev/null
    adb shell 'mount -t debugfs none /sys/kernel/debug 2>/dev/null; echo 1 > /sys/kernel/debug/t4nand/start; echo 1 > /sys/kernel/debug/t4nand/rescan'
    say "dry run (scans the FTL, checks the plan, writes nothing)"
    OUT=$(adb shell 'cd /data/local/tmp && ./t4yaftl lwvm-write lwvm-plan.bin 2>&1' | tr -d '\r'); echo "$OUT" | grep -v -E 'marker|^vfl:'
    grep -q 'dry run OK' <<<"$OUT" || die "dry run failed: nothing was written"
    read -r -p "Write the new LwVM table (LPN 1023 then 0)? [type yes] " a; [ "$a" = yes ] || exit 1
    OUT=$(adb shell 'cd /data/local/tmp && T4_WRITE=1 ./t4yaftl lwvm-write lwvm-plan.bin --yes 2>&1' | tr -d '\r')
    echo "$OUT" | grep -E 'plan|writing|result|lwvm-write'
    grep -q 'lwvm-write: PASS' <<<"$OUT" || die "write FAILED -- the old table is in $W/backup-ios/rdisk0-64k.bin (first 4096 B)"
    adb shell reboot || true
    say "lwvm done.  The phone reboots into iOS (first boot is slower: iOS rebuilds its FTL map).
    When it is up: $0 fill"
    ;;
fill)
    ios_up
    S4=$(iosh '/var/root/mt/devsize /dev/rdisk0s1s4' | tr -d '\r'); S5=$(iosh '/var/root/mt/devsize /dev/rdisk0s1s5' | tr -d '\r')
    [ -n "$S4" ] && [ -n "$S5" ] || die "disk0s1s4/s5 missing: run lwvm first"
    say "LinuxSystem $S4 bytes, Linux $S5 bytes"
    I=$N/images
    [ -f "$I/system-ics5.sfs" ] || { say "downloading system-ics5.sfs (70 MB)"; curl -L -o "$I/system-ics5.sfs" "$SFS_URL"; }
    FEAT='^metadata_csum,^metadata_csum_seed,^orphan_file,^64bit,^huge_file'
    fill_img() { head -c "$2" /dev/zero | tr '\0' '\245' > "$1"; }   # 0xA5: lets mksparse skip untouched blocks
    rm -rf "$W/sysfs"; mkdir -p "$W/sysfs"; free=$(( S4 * 9 / 10 ))
    for v in $SYSTEMS; do
        f=$I/system-$v.sfs; [ -f "$f" ] || { echo "skip $v (no $f)"; continue; }
        sz=$(stat -c %s "$f"); if [ "$sz" -le "$free" ]; then cp "$f" "$W/sysfs/"; free=$((free - sz)); echo "  + system-$v.sfs"; else echo "  - system-$v.sfs does not fit"; fi
    done
    ls "$W"/sysfs/system-*.sfs >/dev/null 2>&1 || die "no system image fits on LinuxSystem"
    say "building ext4 images of exactly the partition sizes"
    fill_img "$W/linuxsystem.img" "$S4"
    mke2fs -q -F -t ext4 -b 4096 -O "$FEAT,^has_journal" -E lazy_itable_init=0,nodiscard -L t4system -d "$W/sysfs" "$W/linuxsystem.img"
    fill_img "$W/linuxdata.img" "$S5"
    mke2fs -q -F -t ext4 -b 4096 -O "$FEAT" -J size=32 -E lazy_itable_init=0,lazy_journal_init=0,nodiscard -L t4data "$W/linuxdata.img"
    e2fsck -fn "$W/linuxsystem.img" >/dev/null && e2fsck -fn "$W/linuxdata.img" >/dev/null
    python3 -I "$I/mksparse.py" "$W/linuxsystem.img" "$W/linuxsystem.t4sp"
    python3 -I "$I/mksparse.py" "$W/linuxdata.img" "$W/linuxdata.t4sp"
    say "writing from iOS (about 2 minutes), then verifying"
    iosh '/var/root/mt/t4-sparseput write /dev/rdisk0s1s4' < "$W/linuxsystem.t4sp"
    iosh '/var/root/mt/t4-sparseput write /dev/rdisk0s1s5' < "$W/linuxdata.t4sp"
    iosh '/var/root/mt/t4-sparseput verify /dev/rdisk0s1s4' < "$W/linuxsystem.t4sp"
    iosh '/var/root/mt/t4-sparseput verify /dev/rdisk0s1s5' < "$W/linuxdata.t4sp"
    rm -f "$W"/*.img "$W"/*.t4sp
    say "fill done.  Put the phone in DFU, then: $0 boot   (or: sudo ./boot-dfu.sh)"
    ;;
boot)
    sudo "$R/boot-dfu.sh"
    ;;
app)
    ios_up
    "$R/app-boot/make-app-boot.sh"
    SSH_PORT=$SSH_PORT "$R/app/install-app.sh"
    ;;
*)
    sed -n '2,26p' "$0" | sed 's/^# \{0,1\}//'
    ;;
esac
