#!/usr/bin/env python3
"""Add/replace files in a gzip newc initrd, creating any missing parent
directory entries first (the kernel's initramfs unpacker silently skips a
file whose parent dir does not exist).
usage: cpio_add.py in.bin out.bin dest=src=mode [...]   (mode octal, e.g. 644)"""
import gzip, sys, os
src, out = sys.argv[1], sys.argv[2]
adds = []
for a in sys.argv[3:]:
    name, path, mode = a.split('=')
    adds.append((name, open(path, 'rb').read(), int(mode, 8)))
d = gzip.decompress(open(src, 'rb').read())
pad4 = lambda n: (4 - n % 4) % 4
entries = []; i = 0
while True:
    assert d[i:i+6] == b'070701', d[i:i+6]
    f = [int(d[i+6+8*k:i+14+8*k], 16) for k in range(13)]
    nsz, fsz = f[11], f[6]; name = d[i+110:i+110+nsz-1].decode()
    p = i + 110 + nsz; p += pad4(p); data = d[p:p+fsz]; p += fsz; p += pad4(p)
    entries.append([f, name, data]); i = p
    if name == 'TRAILER!!!': break
trailer = entries.pop()
names = {e[1]: e for e in entries}
dirs = {n for n, e in names.items() if (e[0][1] & 0o170000) == 0o040000}
ino = max(e[0][0] for e in entries)
def hdr(mode, size): 
    global ino; ino += 1
    return [ino, mode, 0, 0, 1, 0, size, 0, 0, 0, 0, 0, 0]
for name, data, mode in adds:
    parts = name.split('/')
    for k in range(1, len(parts)):
        dn = '/'.join(parts[:k])
        if dn not in dirs:
            entries.append([hdr(0o040755, 0), dn, b'']); dirs.add(dn); print('add dir ', dn)
    if name in names:
        e = names[name]; e[2] = data; e[0][1] = (e[0][1] & ~0o7777) | mode; print('replace ', name, len(data))
    else:
        e = [hdr(0o100000 | mode, len(data)), name, data]; entries.append(e); names[name] = e; print('add file', name, len(data))
o = bytearray()
for f, name, data in entries + [trailer]:
    nb = name.encode() + b'\0'; f = list(f); f[6] = len(data); f[11] = len(nb)
    o += b'070701' + b''.join(b'%08x' % v for v in f) + nb; o += b'\0' * pad4(len(o))
    o += data; o += b'\0' * pad4(len(o))
open(out, 'wb').write(gzip.compress(bytes(o), 9)); print('->', out)
