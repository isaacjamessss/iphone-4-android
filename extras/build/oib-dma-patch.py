#!/usr/bin/env python3
"""Patch openiboot-archeyr.img3 in place: ACM `sendfile` DMAs straight into the
destination (no memcpy). See tools/oib-bigrecv-patch.py for the address map.

Measured with the 64 KB-receive patch: ~1.4 us/byte = openiboot's memcpy into
slow memory, not USB. Changes (payload offsets, linked at 0):
  acm_parse   0x4edac: arm the first transfer at acm_file_ptr if non-NULL
              (else acm_recv_buffer), 512 bytes (HS bulk MPS)
  acm_received finish branch 0x4ee80: memcpy -> nop (data already in place)
  acm_received partial branch 0x4ef00: memcpy -> nop; re-arm at the new
              acm_file_ptr with min(left, 64 KB) (0x4ef34.., last = exact left)
Destinations must be 64-byte aligned (all of ours are).
"""
import struct, sys
src, out = sys.argv[1], sys.argv[2]
d = bytearray(open(src, 'rb').read())
o = 20
while o < len(d):
    t, ts, dl = struct.unpack_from('<4sII', d, o)
    if t[::-1] == b'DATA':
        base = o + 12; break
    o += ts
NOP = 'e320f000'
P = [
    (0x4edac, 'e59f3024 e5933000 e59f205c e5922000 e1a01003 e3a00002',
              'e59f3024 e5931004 e3510000 05931000 e3a02c02 e3a00002'),
    (0x4ee80, 'ebff4f54', NOP),
    (0x4ef00, 'ebff4f34', NOP),
    (0x4ef34, 'e59f303c e5933000 e59f2040 e5922000 e1a01003 e3a00002',
              'e1a02003 e3520801 c3a02801 e59f3028 e5931000 e3a00002'),
]
for off, old, new in P:
    ow = [int(x, 16) for x in old.split()]; nw = [int(x, 16) for x in new.split()]
    cur = list(struct.unpack_from('<%dI' % len(ow), d, base + off))
    assert cur == ow, (hex(off), [hex(x) for x in cur])
    struct.pack_into('<%dI' % len(nw), d, base + off, *nw)
open(out, 'wb').write(d)
print('patched ->', out)
