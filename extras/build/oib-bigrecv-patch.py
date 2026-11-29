#!/usr/bin/env python3
"""Patch openiboot-archeyr.img3 in place (same size) for faster ACM sendfile.

Stock acm_received() re-arms every 512-byte packet into the 1 KB recv buffer,
and every usb_txrx() does a full CleanAndInvalidateCPUDataCache -> ~450 KB/s.
Patch: recv buffer malloc 1 KB -> 64 KB, and the "file still receiving" branch
re-arms with min(left, 64 KB). The last transfer is exactly `left` bytes, so it
completes without a short packet. Commands still use 512-byte transfers.
DATA payload is plaintext, linked at 0 (offsets below = payload offsets).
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
P = [
    # acm_started: acm_recv_buffer = memalign(64, 1024) -> 0x10000
    (0x4f0ec, 'e3a01b01', 'e3a01801'),
    # acm_received partial-file branch: usb_receive_bulk(2, recv_buffer, mps)
    #   -> usb_receive_bulk(2, recv_buffer, min(left, 0x10000)); r3 = new left
    (0x4ef34, 'e59f303c e5933000 e59f2040 e5922000 e1a01003 e3a00002',
              'e1a02003 e3520801 c3a02801 e59f3030 e5931000 e3a00002'),
]
for off, old, new in P:
    ow = [int(x, 16) for x in old.split()]; nw = [int(x, 16) for x in new.split()]
    cur = list(struct.unpack_from('<%dI' % len(ow), d, base + off))
    assert cur == ow, (hex(off), [hex(x) for x in cur])
    struct.pack_into('<%dI' % len(nw), d, base + off, *nw)
open(out, 'wb').write(d)
print('patched ->', out)
