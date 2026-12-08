#!/usr/bin/env bash
# install-app.sh -- put the Ip4Boot app and its boot files on the iPhone 4 (iOS 6.1.3, jailbroken,
# OpenSSH + ldid from Cydia). Run ../app-boot/make-app-boot.sh first. Phone in iOS, on USB.
#   /Applications/Ip4Boot.app       the app ("Boot Android")
#   /usr/bin/ip4boot                what the app runs: kloader -> patched iBEC
#   /var/root/ip4/kloader, iBEC.upgrade
#   /kernelcache /ramdisk /devicetree /applelogo   (iOS System root, ~3 MB)
# Nothing in iOS is replaced; delete those files to remove it.
set -euo pipefail
cd "$(dirname "$0")"; H=$PWD; O=$(dirname "$H")/app-boot/out
SSH_PORT=${SSH_PORT:-2223}
for f in iBEC.upgrade kernelcache ramdisk devicetree applelogo; do
    [ -f "$O/$f" ] || { echo "missing $O/$f: run ../app-boot/make-app-boot.sh first"; exit 1; }
done
command -v iproxy >/dev/null || { echo "install libimobiledevice (iproxy)"; exit 1; }
pgrep -x iproxy >/dev/null || { iproxy "$SSH_PORT" 22 >/dev/null 2>&1 & sleep 1; }
CTL=/tmp/ip4boot-ssh-$$
ios() { ssh -p "$SSH_PORT" -o ControlMaster=auto -o ControlPath="$CTL" -o ControlPersist=300 \
        -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
        -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa root@127.0.0.1 "$@"; }
put() { ios "cat > '$2.new' && mv '$2.new' '$2'" < "$1"; }
echo "ssh root@iPhone (default password alpine)"
ios 'which ldid >/dev/null' || { echo "install ldid from Cydia"; exit 1; }
FREE=$(ios "df -k / | tail -1" | awk '{print $4}')
[ "${FREE:-0}" -gt 8000 ] || { echo "iOS System has only ${FREE} KB free: need ~8 MB"; exit 1; }
ios 'mkdir -p /var/root/ip4'
put "$O/iBEC.upgrade" /var/root/ip4/iBEC.upgrade
put "$H/kloader" /var/root/ip4/kloader;  ios 'chmod 755 /var/root/ip4/kloader'
put "$H/ip4boot" /usr/bin/ip4boot;       ios 'chmod 755 /usr/bin/ip4boot'
for f in kernelcache ramdisk devicetree applelogo; do put "$O/$f" "/$f"; done
A=/Applications/Ip4Boot.app
ios "rm -rf $A.new && mkdir -p $A.new"
for f in Ip4Boot.app/*; do put "$f" "$A.new/$(basename "$f")"; done
ios "cd $A.new && ldid -S Ip4Boot && ldid -S slate-helper && chown -R root:wheel . &&
     chmod 755 . Ip4Boot && chmod 4755 slate-helper && rm -rf $A && mv $A.new $A && sync && su mobile -c uicache"
echo "verifying"
for f in kernelcache ramdisk devicetree applelogo; do
    [ "$(ios "openssl dgst -sha256 /$f 2>/dev/null || sha256sum /$f" | grep -oE '[0-9a-f]{64}')" = "$(sha256sum < "$O/$f" | cut -c1-64)" ] ||
        { echo "/$f did not copy correctly"; exit 1; }
done
echo "installed.  On the phone: open the Ip4Boot app, tap Boot Android."
