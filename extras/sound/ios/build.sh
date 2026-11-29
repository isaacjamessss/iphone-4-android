#!/bin/sh
# build.sh name: name.c -> static armv7 iOS Mach-O `name` (sign on device with ldid -S)
set -e; cd "$(dirname "$0")"
clang -target armv7-none-eabi -mcpu=cortex-a8 -marm -Os -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-stack-protector -mfloat-abi=soft -mno-unaligned-access -Wno-unused-function -c $1.c -o $1.o
ld.lld -T link.ld -o $1.elf $1.o
llvm-objcopy -O binary $1.elf $1.bin
BSS=$(llvm-size -A $1.elf | awk '$1==".bss"{print $2}')
python3 mkmacho.py $1.bin $1 10000 10000 ${BSS:-0}
rm -f $1.o $1.bin
