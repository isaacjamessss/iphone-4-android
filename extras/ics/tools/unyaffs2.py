#!/usr/bin/env python3
"""Extract a YAFFS2 image (2048+64 chunks, packed tags at spare+0) as made by the
Android SDK's mkyaffs2image. Writes files/dirs/symlinks and a metadata list
(path mode uid gid [symlink target]) for building a cpio with correct owners.
usage: unyaffs2.py system.img outdir meta.txt"""
import os, struct, sys
img, out, metaf = sys.argv[1:4]
CH, SP = 2048, 64
objs, data = {}, {}
with open(img, 'rb') as f:
    while True:
        c = f.read(CH + SP)
        if len(c) < CH + SP: break
        seq, oid, cid, n = struct.unpack_from('<4I', c, CH)
        if seq in (0, 0xffffffff): continue
        oid &= 0x0fffffff
        if cid == 0 or (struct.unpack_from('<I', c, CH + 4)[0] & 0x80000000):
            typ, parent = struct.unpack_from('<iI', c, 0)
            name = c[10:266].split(b'\0')[0].decode()
            mode, uid, gid = struct.unpack_from('<3I', c, 268)
            size, equiv = struct.unpack_from('<iI', c, 292)
            alias = c[300:460].split(b'\0')[0].decode(errors='replace') if typ == 2 else ''
            objs[oid] = (typ, parent, name, mode, uid, gid, size, alias, seq)
        else:
            data.setdefault(oid, {})[cid] = c[:n]
def path(oid):
    parts = []
    while oid in objs and oid != 1:
        t, p, name = objs[oid][:3]
        parts.append(name); oid = p
    return '/'.join(reversed(parts))
meta = []
for oid in sorted(objs, key=lambda o: path(o).count('/')):
    typ, parent, name, mode, uid, gid, size, alias, seq = objs[oid]
    if oid == 1: continue
    p = path(oid); dst = os.path.join(out, p)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if typ == 3:
        os.makedirs(dst, exist_ok=True)
    elif typ == 1:
        ch = data.get(oid, {})
        b = b''.join(ch[i] for i in sorted(ch))[:size]
        assert len(b) == size, (p, len(b), size)
        open(dst, 'wb').write(b)
    elif typ == 2:
        if os.path.lexists(dst): os.remove(dst)
        os.symlink(alias, dst)
    else:
        print('skip type', typ, p); continue
    meta.append('%s %o %d %d %s' % (p, mode, uid, gid, alias if typ == 2 else ''))
open(metaf, 'w').write('\n'.join(meta) + '\n')
print(len(meta), 'objects')
