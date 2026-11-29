#!/bin/sh
# Build the ICS audio HAL with the AOSP arm-eabi-4.8 gcc against the phone's own bionic libs.
set -e; cd "$(dirname "$0")"; R=../..
CC=$R/src/arm-eabi-4.8/bin/arm-eabi-gcc
$CC -O2 -fPIC -shared -nostdlib -march=armv7-a -mfloat-abi=softfp -Wl,--hash-style=sysv -Wl,-soname,audio.primary.appleipodtouch4g.so \
    -o audio.primary.appleipodtouch4g.so audio_hw_t4.c $R/ics/system/lib/libc.so $R/ics/system/lib/liblog.so -lgcc
