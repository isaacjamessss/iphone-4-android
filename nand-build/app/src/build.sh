#!/usr/bin/env bash
# build.sh -- Ip4Boot.app for iOS 6 (armv7), and Ip4Boot.app.tar for install.sh
set -euo pipefail
cd "$(dirname "$0")"
SDK=$HOME/Legacy-iOS-SDKs/iPhoneOS6.1.sdk
LD=$HOME/Projects/iphone4s/tools/ioschain/bin/arm-apple-darwin11-ld
CF=(-target armv7-apple-ios6.0 -isysroot "$SDK" -Os -fuse-ld="$LD" -Wno-deprecated-declarations)
clang "${CF[@]}" -fno-objc-arc main.m -framework UIKit -framework Foundation \
    -framework CoreGraphics -framework QuartzCore -o Ip4Boot
clang "${CF[@]}" helper.c -o slate-helper
rm -rf Ip4Boot.app && mkdir Ip4Boot.app
cp Ip4Boot slate-helper Info.plist icon*.png Ip4Boot.app/
echo built Ip4Boot.app
