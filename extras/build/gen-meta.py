#!/usr/bin/env python3
"""Write mkinitrd/unyaffs2-style metadata for a tree: "relpath octalmode uid gid [symlinktarget]".
usage (as root if the tree is root-owned): gen-meta.py DIR > meta.txt"""
import os, stat, sys
root = sys.argv[1]
for dp, dns, fns in os.walk(root):
    dns.sort(); fns.sort()
    for n in dns + fns:
        full = os.path.join(dp, n); rel = os.path.relpath(full, root); st = os.lstat(full)
        line = '%s %o %d %d' % (rel, st.st_mode, st.st_uid, st.st_gid)
        if stat.S_ISLNK(st.st_mode): line += ' ' + os.readlink(full)
        print(line)
