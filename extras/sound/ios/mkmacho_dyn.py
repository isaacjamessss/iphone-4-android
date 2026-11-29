#!/usr/bin/env python3
"""Wrap a flat ARM image (linked at BASE) into a dyld-linked armv7 MH_EXECUTE for iOS 6.
usage: mkmacho_dyn.py flat.bin out BASE_hex MAIN_hex IMP_hex bss_bytes dylib1,dylib2.. sym@ordinal ...
IMP = address of a u32 table the code calls through; symbols are bound into it in order."""
import struct, sys
flat = open(sys.argv[1], 'rb').read(); out = sys.argv[2]
base, main, imp, bss = int(sys.argv[3], 16), int(sys.argv[4], 16), int(sys.argv[5], 16), int(sys.argv[6])
dylibs = sys.argv[7].split(','); syms = [(s.split('@')[0], int(s.split('@')[1])) for s in sys.argv[8:]]
seg_va = base - 0x1000
if len(flat) < 0x20000 - base + 4: flat = flat + b'\0' * (0x20000 - base + 4 - len(flat))   # .data page must be file-backed
text_fs = (0x1000 + len(flat) + 0xfff) & ~0xfff
text_vs = (0x1000 + len(flat) + bss + 0xfff) & ~0xfff
def uleb(v):
    o = bytearray()
    while True:
        b = v & 0x7f; v >>= 7
        o.append(b | (0x80 if v else 0))
        if not v: return bytes(o)
bind = bytearray()
for i, (name, ordn) in enumerate(syms):
    bind.append(0x10 | ordn)                      # SET_DYLIB_ORDINAL_IMM
    bind.append(0x40); bind += name.encode() + b'\0'   # SET_SYMBOL_TRAILING_FLAGS_IMM
    bind.append(0x51)                             # SET_TYPE_IMM pointer
    bind.append(0x70 | 2); bind += uleb(imp + 4 * i - 0x20000)   # SET_SEGMENT_AND_OFFSET_ULEB seg 1 (__TEXT)
    bind.append(0x90)                             # DO_BIND
bind.append(0x00)
while len(bind) % 4: bind.append(0)
strtab = b'\0\0\0\0'
le_off = text_fs; le = bytes(bind) + strtab; le_sz = (len(le) + 0xfff) & ~0xfff
def seg(name, va, vs, fo, fs, maxp, initp):
    return struct.pack('<II16sIIIIIIII', 1, 56, name.encode(), va, vs, fo, fs, maxp, initp, 0, 0)
cmds = seg('__PAGEZERO', 0, seg_va, 0, 0, 0, 0)
DATA = 0x20000   # linker script puts .data/.bss here
t_fs = DATA - seg_va
cmds += seg('__TEXT', seg_va, t_fs, 0, t_fs, 5, 5)
cmds += seg('__DATA', DATA, text_vs - t_fs, t_fs, text_fs - t_fs, 3, 3)
cmds += seg('__LINKEDIT', seg_va + text_vs, le_sz, le_off, len(le), 1, 1)
cmds += struct.pack('<12I', 0x80000022, 48, 0, 0, le_off, len(bind), 0, 0, 0, 0, 0, 0)   # LC_DYLD_INFO_ONLY
cmds += struct.pack('<6I', 2, 24, 0, 0, le_off + len(bind), len(strtab))                # LC_SYMTAB (empty)
cmds += struct.pack('<20I', 0xb, 80, *([0] * 18))                                        # LC_DYSYMTAB (empty)
dl = b'/usr/lib/dyld\0'; dl += b'\0' * ((-len(dl) - 12) % 4)
cmds += struct.pack('<III', 0xe, 12 + len(dl), 12) + dl                                  # LC_LOAD_DYLINKER
for d in dylibs:
    nm = d.encode() + b'\0'; nm += b'\0' * ((-len(nm) - 24) % 4)
    cmds += struct.pack('<IIIIII', 0xc, 24 + len(nm), 24, 2, 0x10000, 0x10000) + nm     # LC_LOAD_DYLIB
cmds += struct.pack('<IIQQ', 0x80000028, 24, main - seg_va, 0)                           # LC_MAIN
ncmds = 9 + len(dylibs) - 3 + 3
ncmds = cmds.count(b'')  # placeholder, recomputed below
# count load commands by walking
n = 0; o = 0
while o < len(cmds): n += 1; o += struct.unpack_from('<I', cmds, o + 4)[0]
hdr = struct.pack('<IiiIIII', 0xfeedface, 12, 9, 2, n, len(cmds), 0x85)   # NOUNDEFS|DYLDLINK|TWOLEVEL
assert 28 + len(cmds) < 0x1000
img = bytearray(hdr + cmds); img += b'\0' * (0x1000 - len(img)); img += flat; img += b'\0' * (text_fs - len(img))
img += le; img += b'\0' * (le_off + le_sz - len(img))
open(out, 'wb').write(img)
