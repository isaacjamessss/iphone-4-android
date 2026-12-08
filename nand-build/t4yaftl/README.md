# t4yaftl: n72-linux VSVFL + YAFTL on the iPhone 4 (read-only)

Core from github.com/n72-linux/linux `drivers/block/n72-nand` (GPL-2.0, copy and
commit in `../n72-ref/SOURCE.txt`): `n72-yaftl-core.[ch]` UNMODIFIED,
`t4-vsvfl.c` = `n72-vsvfl.c` + the iOS 6 / A4 changes listed at its top
(vendor 0x100014, iOS 6 context choice with the 0x0C marker, strict checksum).
`host.c` = backend over the probe kernel's debugfs `t4nand/raw` + LwVM handling
as on the 4S (SlateOS `sftl_lwvm.c`, `lwvm.py`). No write path at all.

Build: `./build.sh` -> `t4yaftl` (static ARM) + `t4yaftl-host` (offline:
`./t4yaftl-host lwvm-file ref-ios/rdisk0-64k.bin`).

## Run (probe kernel: `./touch/boot-touch.sh nand`, then adb)
```
adb push t4yaftl /data/local/tmp/ ; adb push ref-ios /data/local/tmp/ref-ios
adb shell
  mount -t debugfs none /sys/kernel/debug
  echo 1 > /sys/kernel/debug/t4nand/start ; echo 1 > /sys/kernel/debug/t4nand/rescan
  cd /data/local/tmp
  ./t4yaftl info          # VFL: expect ftl_blocks 1952, vendor 0x100014 accepted
  ./t4yaftl vcheck 512    # our VFL == kernel VSVFL page for page (0 mismatches)
  ./t4yaftl open          # clean CX01 context?  if not: ./t4yaftl open -r (scan)
  ./t4yaftl lwvm          # System HX 8192 x 145069, Data ENCRYPTED, p2 H+
  ./t4yaftl verify ref-ios  # LPN 0-7 and System's first page == iOS's own reads
```
Run in the FOREGROUND (background dies with the adb shell).  Add
`T4_RESTORE=1` to the lwvm/verify/read commands if `open` needed `-r`.

## Ground truth (iOS 6.1.3, 2026-12-06, ref-ios/README.txt)
- LwVM at disk0 byte 0, CRC over 4096 B; **backup copy at LPN 1023** (last page of
  chunk 0), identical.  Write order for an edit: LPN 1023, then LPN 0 (as the 4S).
- **chunk 8 MiB** (4S/mini 16 MiB), media 8043577344, 958 chunks: System 1-142,
  Data first chunk 169 (map not contiguous), "Apple HFS/HFS+" 0.5 MiB at 952
  (unknown origin, keep), free 953-957.
- 8 KiB everywhere: YAFTL page = device sector = HFSX block.
- Data (attr bit 48) = EMF-encrypted at the FTL (openiBoot: Data uses the EMF key,
  IV = logical page; other partitions the default per-page key) and mounted
  `protect` (per-file keys) -> never decoded; Linux gets its own partition.
- iOS: `/dev/rdisk0`, `rdisk0s1` O_RDWR = "Resource busy" (as the 4S) -> the LwVM
  edit must come from Linux; an unmounted slice (`rdisk0s1s3`) opens O_RDWR fine
  -> once "Linux" exists, iOS can fill it (system + data.img) over ssh.

## Plan (4S recipe, iPhone 4 numbers)
1. t4yaftl read-only on the phone: info, vcheck, open, lwvm, verify all pass.
2. iOS: `../ios/t4-hfs plan MIB` then `resize MIB --yes` (Data shrink; Data uses
   ~3.1 GiB, tool keeps >= 512 MiB free, whole 8 MiB chunks).
3. LwVM plan offline (port lwvm.py with chunk 8 MiB / media 8043577344, keep p2,
   new "Linux" from Data's tail chunks), validate with iOS 6.1.3's own checker
   (lwvm_validate.py idea on our kernelcache /var/root/kc613.bin).
4. Linux: write LPN 1023 + 0 through the n72 writer (needs H2FMI program/erase
   in the kernel: today api.c/h2fmi return -ENODEV), iOS reboot check.
5. iOS fills disk0s1s4 (system image + data.img); Linux mounts it, /data rw
   through the kernel YAFTL block driver (n72-yaftl-blk.c port).
