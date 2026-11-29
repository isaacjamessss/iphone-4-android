#!/usr/bin/env python3
"""Remove entries from a gzip newc initrd. usage: cpio_remove.py in.bin out.bin path [path...]"""
import gzip, sys
src, out, drop = sys.argv[1], sys.argv[2], set(sys.argv[3:])
d = gzip.decompress(open(src, 'rb').read()); o = bytearray(); i = 0; gone = set()
pad4 = lambda n: (4 - n % 4) % 4
while True:
    assert d[i:i+6] == b'070701', d[i:i+6]
    f = [int(d[i+6+8*k:i+14+8*k], 16) for k in range(13)]
    nsz, fsz = f[11], f[6]; name = d[i+110:i+110+nsz-1].decode()
    p = i + 110 + nsz; p += pad4(p); p += fsz; p += pad4(p)
    if name in drop: gone.add(name); print('removed', name, fsz)
    else: o += d[i:p]
    i = p
    if name == 'TRAILER!!!': break
missing = drop - gone
if missing: sys.exit('NOT FOUND: ' + ' '.join(sorted(missing)))
open(out, 'wb').write(gzip.compress(bytes(o), 9)); print('entries kept ->', out)
