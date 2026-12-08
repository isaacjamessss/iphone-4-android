#!/usr/bin/env bash
# build.sh -- iOS 6 armv7 tools for the iPhone 4 (toolchain of the 4S: ~/Projects/iphone4s/tools/ioschain)
set -euo pipefail
cd "$(dirname "$0")"
SDK=$HOME/Legacy-iOS-SDKs/iPhoneOS6.1.sdk
LD=$HOME/Projects/iphone4s/tools/ioschain/bin/arm-apple-darwin11-ld
clang -target armv7-apple-ios6.0 -isysroot "$SDK" -Os -fuse-ld="$LD" -Wall t4-hfs.c -o t4-hfs
echo "built t4-hfs (sign on the phone: ldid -S)"
