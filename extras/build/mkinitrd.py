#!/usr/bin/env python3
"""Build a gzip newc initrd from a directory tree.
usage: mkinitrd.py rootdir out.bin [meta.txt prefix]...
meta.txt lines: "path octalmode uid gid [symlinktarget]" (tools/unyaffs2.py);
paths get `prefix/` prepended (e.g. system). Entries without metadata: root:root,
mode from the filesystem (dirs 0755, files keep exec bit -> 0755 else 0644).
Device nodes cannot live in the tree: add them with tools/cpio_add.py-style
DEV lines in rootdir/.devnodes ("path c|b major minor octalmode")."""
import gzip, os, stat, sys
root, out = sys.argv[1], sys.argv[2]
meta = {}
args = sys.argv[3:]
for i in range(0, len(args), 2):
    mf, pre = args[i], args[i + 1]
    for line in open(mf):
        p = line.split()
        if len(p) < 4: continue
        meta[pre + '/' + p[0]] = (int(p[1], 8), int(p[2]), int(p[3]))
o = bytearray(); ino = [300000]
def ent(name, mode, uid, gid, data=b'', rdev=(0, 0)):
    ino[0] += 1
    nb = name.encode() + b'\0'
    hdr = '070701' + ''.join('%08x' % v for v in (
        ino[0], mode, uid, gid, 1, 0, len(data), 0, 0, rdev[0], rdev[1], len(nb), 0))
    o.extend(hdr.encode()); o.extend(nb)
    o.extend(b'\0' * ((-len(o)) % 4)); o.extend(data); o.extend(b'\0' * ((-len(o)) % 4))
for dp, dns, fns in os.walk(root):
    dns.sort(); fns.sort()
    rel = os.path.relpath(dp, root)
    for n in dns + fns:
        full = os.path.join(dp, n); r = os.path.normpath(os.path.join(rel, n))
        if r == '.devnodes': continue
        st = os.lstat(full)
        m, u, g = meta.get(r, (None, 0, 0))
        if stat.S_ISLNK(st.st_mode):
            ent(r, 0o120777, u, g, os.readlink(full).encode())
        elif stat.S_ISDIR(st.st_mode):
            ent(r, m if m and stat.S_ISDIR(m) else (0o40755), u, g)
        else:
            if m is None or not stat.S_ISREG(m):
                m = 0o100755 if st.st_mode & 0o111 else 0o100644
            ent(r, m, u, g, open(full, 'rb').read())
dn = os.path.join(root, '.devnodes')
if os.path.exists(dn):
    for line in open(dn):
        p = line.split()
        if len(p) == 5:
            t = 0o20000 if p[1] == 'c' else 0o60000
            ent(p[0], t | int(p[4], 8), 0, 0, rdev=(int(p[2]), int(p[3])))
ent('TRAILER!!!', 0, 0, 0)
open(out, 'wb').write(gzip.compress(bytes(o), 9))
print('%s: %d bytes raw, %d gz' % (out, len(o), os.path.getsize(out)))
