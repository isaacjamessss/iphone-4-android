#!/bin/sh
# build-dyn.sh name dylibs sym@ord...: dyld-linked static-layout iOS tool (IMP[] table bound by dyld)
set -e; cd "$(dirname "$0")"; n=$1; shift; libs=$1; shift
clang -target armv7-none-eabi -mcpu=cortex-a8 -marm -Os -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-stack-protector -mfloat-abi=soft -mno-unaligned-access -ffixed-r9 -c $n.c -o $n.o
ld.lld -T link-dyn.ld -e main -o $n.elf $n.o
llvm-objcopy -O binary $n.elf $n.bin
M=$(llvm-nm $n.elf | awk '$3=="main"{print $1}'); I=$(llvm-nm $n.elf | awk '$3=="IMP"{print $1}'); B=$(llvm-size -A $n.elf | awk '$1==".bss"{print $2}')
python3 mkmacho_dyn.py $n.bin $n 10000 $M $I ${B:-0} $libs "$@"
rm -f $n.o $n.bin
