#!/usr/bin/env python3
"""Wrap a flat ARM binary (linked at BASE) into a static armv7 MH_EXECUTE for iOS.
usage: mkmacho.py flat.bin out BASE_hex ENTRY_hex [bss_bytes]
Layout: __PAGEZERO [0,0x1000), __TEXT at BASE-0x1000 (Mach-O header page + flat image), rwx."""
import struct, sys
flat = open(sys.argv[1], 'rb').read(); out = sys.argv[2]
base = int(sys.argv[3], 16); entry = int(sys.argv[4], 16); bss = int(sys.argv[5]) if len(sys.argv) > 5 else 0
seg_va = base - 0x1000
filesz = 0x1000 + len(flat); filesz = (filesz + 0xfff) & ~0xfff
vmsz = (0x1000 + len(flat) + bss + 0xfff) & ~0xfff
def seg(name, va, vs, fo, fs, maxp, initp):
    return struct.pack('<II16sIIIIIIII', 1, 56, name.encode(), va, vs, fo, fs, maxp, initp, 0, 0)
cmds = seg('__PAGEZERO', 0, 0x1000, 0, 0, 0, 0) + seg('__TEXT', seg_va, vmsz, 0, filesz, 7, 7)
regs = [0] * 17; regs[15] = entry; regs[16] = 0x10 | (0x20 if entry & 1 else 0)   # cpsr: user mode (+T)
regs[15] &= ~1
thread = struct.pack('<IIII', 5, 16 + 17 * 4, 1, 17) + struct.pack('<17I', *regs)   # LC_UNIXTHREAD, ARM_THREAD_STATE
cmds += thread
hdr = struct.pack('<IiiIIII', 0xfeedface, 12, 9, 2, 3, len(cmds), 0x1)   # armv7, MH_EXECUTE, MH_NOUNDEFS
img = bytearray(hdr + cmds); img += b'\0' * (0x1000 - len(img)); img += flat; img += b'\0' * (filesz - len(img))
open(out, 'wb').write(img)
