#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
LwVM plan for the iPhone 4 (n92, iOS 6.1.3, 8 GB), after iOS shrank System and
Data with ../ios/t4-hfs.  Rules from the 4S/iPad mini lwvm.py (SlateOS
devices/a5/tools/nand-volume), constants for this phone:

  chunk 8 MiB; virtual space [LOW, BOUND) = [0x8000, 0x8000 + 950 chunks),
  which the stock table fills exactly (System, Data, "Apple HFS/HFS+" ends AT
  BOUND); partition offsets map through the chunk map RELATIVE to the
  partition's start (starts are not chunk aligned).

The two holes the shrink left in virtual space become two new partitions --
nothing existing moves, every existing chunk index keeps its physical chunk:
  "LinuxSystem"  [System's new end, Data's start)      (~325 MiB)
  "Linux"        [Data's new end, Apple HFS's start)   (~3.2 GiB)

  t4lwvm.py show HEADER
  t4lwvm.py plan HEADER OUT --system-bytes N --data-bytes N
Nothing here touches a device.  HEADER = the 4096 bytes at LPN 0 (also LPN 1023).
"""
import argparse
import struct
import sys
import uuid
import zlib

HDR = 4096
SECTOR = 8192                     # device sector, HFS block, YAFTL page
CHUNK = 8 << 20
MEDIA = 8043577344
NCHUNKS = MEDIA // CHUNK          # 958
LOW = 0x4000 + 2 * SECTOR         # 0x8000: System's start
BOUND = LOW + (NCHUNKS - 8) * CHUNK
MAGIC = bytes.fromhex('6a9088cf8afd630ae351e24887e0b98b')
HFS_TYPE = bytes.fromhex('48465300000011aaaa1100306543ecac')
LINUX_TYPE = bytes.fromhex('0fc63daf848347728e793d69d8477de4')
M_HEADER, M_FREE, M_PAST = 0xF000, 0xF111, 0xF3FF
ENTRIES, MAP = 0x200, 0x800
ENCRYPTED = 1 << 48


class E(Exception):
    pass


def chunks(n):
    return (n + CHUNK - 1) // CHUNK


class Part:
    def __init__(self, raw):
        self.type, self.uuid = raw[0:16], raw[16:32]
        self.start, self.end, self.attr = struct.unpack_from('<QQQ', raw, 32)
        self.name = raw[56:128].decode('utf-16le', 'replace').split('\0')[0]

    @classmethod
    def new(cls, name, start, end, ptype=LINUX_TYPE):
        p = cls(bytes(128))
        p.type, p.uuid, p.start, p.end, p.attr, p.name = ptype, uuid.uuid4().bytes, start, end, 0, name
        return p

    def pack(self):
        n = self.name.encode('utf-16le')[:72]
        return self.type + self.uuid + struct.pack('<QQQ', self.start, self.end, self.attr) + n + bytes(72 - len(n))


class Header:
    def __init__(self, raw):
        raw = bytes(raw[:HDR])
        if raw[:16] != MAGIC:
            raise E('no LwVM magic')
        self.raw = raw
        self.media, n, self.crc = struct.unpack_from('<QII', raw, 0x20)
        if self.media != MEDIA:
            raise E('media %d, this tool is for %d' % (self.media, MEDIA))
        self.parts = [Part(raw[ENTRIES + 128 * i:ENTRIES + 128 * i + 128]) for i in range(n)]
        self.map = list(struct.unpack_from('<1024H', raw, MAP))

    def crc_ok(self):
        b = bytearray(self.raw)
        b[0x2c:0x30] = bytes(4)
        return zlib.crc32(b) & 0xffffffff == self.crc

    def pack(self):
        b = bytearray(self.raw)
        struct.pack_into('<QII', b, 0x20, self.media, len(self.parts), 0)
        for i in range(8):
            b[ENTRIES + 128 * i:ENTRIES + 128 * i + 128] = self.parts[i].pack() if i < len(self.parts) else bytes(128)
        struct.pack_into('<1024H', b, MAP, *self.map)
        struct.pack_into('<I', b, 0x2c, zlib.crc32(b) & 0xffffffff)
        return bytes(b)

    def chunks_of(self, p):
        out = {}
        for c, v in enumerate(self.map):
            if v < 0xF000 and v >> 12 == p:
                if (v & 0xfff) in out:
                    raise E('partition %d index %d twice' % (p, v & 0xfff))
                out[v & 0xfff] = c
        return out

    def free(self):
        return [c for c in range(1, NCHUNKS) if self.map[c] == M_FREE]


def check(h):
    if not h.crc_ok():
        raise E('CRC')
    if len(h.parts) > 8:
        raise E('more than 8 partitions')
    for i, p in enumerate(h.parts):
        if p.type == bytes(16) or p.uuid == bytes(16):
            raise E('%d: zero type/uuid' % i)
        if p.start < LOW or p.end > BOUND or p.start >= p.end:
            raise E('%d %s: range %#x..%#x outside [%#x, %#x)' % (i, p.name, p.start, p.end, LOW, BOUND))
        if p.start % SECTOR or p.end % SECTOR:
            raise E('%d: not sector aligned' % i)
        for j in range(i):
            q = h.parts[j]
            if p.start < q.end and q.start < p.end:
                raise E('%d overlaps %d' % (i, j))
        if sorted(h.chunks_of(i)) != list(range(chunks(p.end - p.start))):
            raise E('%d %s: chunk indices do not cover 0..%d' % (i, p.name, chunks(p.end - p.start) - 1))
    if h.map[0] != M_HEADER:
        raise E('chunk 0')
    for c in range(1, NCHUNKS):
        v = h.map[c]
        if v != M_FREE and (v >= 0xF000 or v >> 12 >= len(h.parts)):
            raise E('chunk %d = %#x' % (c, v))
    for c in range(NCHUNKS, 1024):
        if h.map[c] != M_PAST:
            raise E('chunk %d past media = %#x' % (c, h.map[c]))
    if len({p.uuid for p in h.parts}) != len(h.parts):
        raise E('uuid shared')


def describe(h):
    out = ['CRC %08x %s, %d partitions, free chunks %s' % (h.crc, 'ok' if h.crc_ok() else 'BAD', len(h.parts), h.free())]
    for i, p in enumerate(h.parts):
        cs = h.chunks_of(i)
        out.append('  %d %-14s %#11x..%#11x %9.2f MiB %4d chunks (phys %d..%d) attr %#x %s' % (
            i, p.name, p.start, p.end, (p.end - p.start) / 2**20, len(cs), min(cs.values()),
            max(cs.values()), p.attr, 'HFS' if p.type == HFS_TYPE else 'Linux' if p.type == LINUX_TYPE else p.type.hex()))
    return '\n'.join(out)


def plan(h, sys_bytes, data_bytes, lsys_bytes=512 << 20):
    """System shrunk (sys_bytes < its size): LinuxSystem in System's hole, Linux in Data's.
    System kept (sys_bytes None or == its size): LinuxSystem (lsys_bytes) then Linux, both in Data's hole."""
    check(h)
    names = [p.name for p in h.parts]
    if names[:2] != ['System', 'Data'] or len(h.parts) != 3 or h.parts[1].attr != ENCRYPTED:
        raise E('expected System, Data (encrypted), Apple HFS: %s' % names)
    s, d, a = h.parts
    if sys_bytes is None or sys_bytes == s.end - s.start:
        sys_bytes = s.end - s.start
        keep_sys = True
    else:
        keep_sys = False
    for what, p, n in (('System', s, sys_bytes), ('Data', d, data_bytes)):
        if keep_sys and p is s:
            continue
        if n % SECTOR or n <= 0 or n >= p.end - p.start:
            raise E('%s: %d bytes must be a sector multiple below %d' % (what, n, p.end - p.start))
    if s.end != d.start or d.end != a.start:
        raise E('System, Data, Apple HFS are not back to back')
    m = list(h.map)
    pool = []
    for idx, (p, n) in enumerate(((s, sys_bytes), (d, data_bytes))):
        keep = chunks(n)
        for i, c in h.chunks_of(idx).items():
            if i >= keep:
                pool.append(c)
                m[c] = M_FREE
    pool = sorted(pool + h.free())
    new_sys_end, new_data_end = s.start + sys_bytes, d.start + data_bytes
    if keep_sys:
        if lsys_bytes % SECTOR or new_data_end + lsys_bytes + (64 << 20) > a.start:
            raise E('Data hole too small for a %d-byte LinuxSystem' % lsys_bytes)
        lsys = Part.new('LinuxSystem', new_data_end, new_data_end + lsys_bytes)
        lin = Part.new('Linux', new_data_end + lsys_bytes, a.start)
    else:
        lsys = Part.new('LinuxSystem', new_sys_end, d.start)
        lin = Part.new('Linux', new_data_end, a.start)
    need = chunks(lsys.end - lsys.start) + chunks(lin.end - lin.start)
    if need > len(pool):
        raise E('need %d chunks, %d free' % (need, len(pool)))
    k = 0
    for pi, p in ((3, lsys), (4, lin)):
        for i in range(chunks(p.end - p.start)):
            m[pool[k]] = (pi << 12) | i
            k += 1
    out = Header(h.raw)
    out.map = m
    out.parts[0].end = new_sys_end
    out.parts[1].end = new_data_end
    out.parts += [lsys, lin]
    raw = out.pack()
    out = Header(raw)
    check(out)
    # every chunk System and Data keep stays where it was
    for i in (0, 1, 2):
        old, new = h.chunks_of(i), out.chunks_of(i)
        if any(old[j] != c for j, c in new.items()):
            raise E('partition %d moved a chunk' % i)
    return out, raw, len(pool) - need


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('show'); s.add_argument('header')
    s = sub.add_parser('plan'); s.add_argument('header'); s.add_argument('out')
    s.add_argument('--system-bytes', type=int, default=None); s.add_argument('--data-bytes', type=int, required=True)
    s.add_argument('--linuxsystem-bytes', type=int, default=512 << 20)
    a = ap.parse_args()
    try:
        h = Header(open(a.header, 'rb').read())
        if a.cmd == 'show':
            check(h)
            print(describe(h))
            return 0
        out, raw, spare = plan(h, a.system_bytes, a.data_bytes, a.linuxsystem_bytes)
        open(a.out, 'wb').write(raw)
        print(describe(out))
        print('%d free chunks left unassigned; wrote %s (%d bytes, CRC %08x)' % (spare, a.out, len(raw), out.crc))
    except (E, OSError) as e:
        print('t4lwvm: %s' % e, file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
