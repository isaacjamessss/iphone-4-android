# NAND build: Android installed on the iPhone 4's own storage

**This folder is a separate build.** Everything else in this repo (`../boot.sh`, `../boot/`) is the
**RAM build**: it writes nothing to the phone, and its instructions do not apply here. Use only the
commands in this file for the NAND build.

| | RAM build (`../boot.sh`) | NAND build (this folder) |
|---|---|---|
| Android | loaded over USB every boot, lost at reboot | `/system` + `/data` on new flash partitions next to iOS |
| Your apps, settings, Wi-Fi passwords, music | forgotten at every reboot | kept |
| Changes the phone | no | yes: shrinks iOS's Data partition, adds two Linux partitions (iOS keeps working) |
| Boot from | DFU + PC, every time | DFU + PC, **or the Ip4Boot app in iOS (no computer)** |

Android 4.0.2 ICS (SDK 4.0 r2 system image) with Wi-Fi, touch, brightness, screen off, power menu,
persistent `/sdcard`. Phone: **iPhone 4 CDMA 8 GB (iPhone3,3), iOS 6.1.3**,
jailbroken, OpenSSH + ldid from Cydia. That is the only tested phone; the installer refuses others.

## 0. Before you start

- Make an iTunes/Finder backup. The installer backs up the partition table, but shrinking partitions is
  never risk-free.
- PC: Linux with `libimobiledevice` (`iproxy`, `ideviceinfo`), `adb`, `python3` (+ `pyusb`,
  `cryptography`), `e2fsprogs` (`mke2fs`), `curl`, and for the app also `clang` + `llvm-objcopy`.
- Clone this whole repo: the DFU boot reuses `../boot` and `../tools` from the RAM build.
- Default iOS root password is `alpine`; change it afterwards.

## 1. Install Android on the NAND (once)

Run the stages in order; each one says what to do next and asks before writing anything.

```
cd nand-build
./install-nand.sh ios-prep   # phone in iOS: backs up the LwVM table, shrinks iOS Data, plans the partitions
./install-nand.sh lwvm       # phone in DFU: boots a probe kernel, writes the new partition table
./install-nand.sh fill       # phone in iOS: writes the Android system image + an empty /data
./install-nand.sh boot       # phone in DFU: boots Android from the NAND
```

`fill` downloads `system-ics5.sfs` (70 MB) from this repo's `nand-1` release. Settings
(`DATA_MIB`, `SYSTEM_MIB`, `SSH_PORT`) are listed by `./install-nand.sh` with no arguments.

## 2a. Boot from a PC (DFU)

```
./boot-dfu.sh                # phone in DFU (hold power+home 10 s, release power, keep home 10 s)
```

## 2b. Boot from iOS with the Ip4Boot app (no computer)

One-time setup, phone in iOS on USB:

```
./install-nand.sh app        # = app-boot/make-app-boot.sh, then app/install-app.sh
```

`app-boot/make-app-boot.sh` downloads 4 small files of Apple's iOS 6.1.3 firmware straight from Apple
(no Apple file is stored in this repo), decrypts them with the published keys and patches iBEC
(`app-boot/patch-ibec-upgrade-n92.py`: boots `/kernelcache` from iOS's System partition, powers the
display, never writes NVRAM). `app/install-app.sh` copies the app, `kloader`, the patched iBEC and ~3 MB
of boot files to the phone.

Then on the phone: open **Ip4Boot**, tap **Boot Android**. To return to iOS, power off from the power
menu and turn the phone on, or reboot from Android.

## Buttons (no on-screen navigation bar)

| button | action |
|---|---|
| Home | Home |
| hold Home | Back |
| double-tap Home | recent apps |
| Power | screen off / on |
| hold Power | power menu (Power off really turns the phone off) |
| volume | volume |

## Your Wi-Fi MAC address

The ramdisk and system image carry a placeholder Wi-Fi MAC (`02:1a:11:00:00:01`), as in the RAM build.
Wi-Fi works with it. To use your phone's real MAC, edit `system/etc/firmware/nvram.txt` (`macaddr=`) in
`ramdisk/initrd-icsflash.bin` with `ramdisk/src/cpio_patch.py`, then rebuild both stubs, since each
stub records the ramdisk size:

```
QUIET=1 T4_MEM_MB=512 T4_INITRD=ramdisk/initrd-icsflash.bin python3 ramdisk/src/build-t4stub.py ramdisk/stub-dfu.bin
QUIET=1 T4_MEM_MB=496 T4_INITRD=ramdisk/initrd-icsflash.bin T4_INITRD_ADDR=0x08000000 \
    python3 ramdisk/src/build-t4stub.py ramdisk/stub-app.bin
```

## Known issues

- Charging state comes from the PMU via a script. Implausible battery readings are ignored (it then shows
  the last good value or 80 %).
- `adb reboot` hangs; reboot from the power menu or with `adb shell /system/bin/reboot`.
- If the phone ever ignores power+home, disconnect the battery. Seen during development after
  experimental PMU writes, not with this build.

## What is in this folder

| path | what |
|---|---|
| `install-nand.sh` | the installer (stages above) |
| `boot-dfu.sh` | DFU boot (`probe` mode = the installer's partitioning kernel) |
| `kernel/zImage`, `kcaves.bin` | Linux 3.0.8 (iDroid) with the NAND driver (VSVFL + YAFTL + AES, read/write), display hand-over from iBEC, keys, power off, xt_qtaguid |
| `kernel/iphone4-nand-kernel.patch`, `t4nand.config`, `kernel-base.txt` | its full source diff against iDroid-kernel `3f971a67`, and the config |
| `ramdisk/initrd-icsflash.bin`, `stub-dfu.bin`, `stub-app.bin` | the boot ramdisk (mounts `/system` + `/data` from the NAND) and the two boot stubs |
| `ramdisk/src/` | the ramdisk's own scripts (`flash-init.sh` = `/init`, `init.rc`, key map, battery, Wi-Fi, vold) |
| `ios-tools/` | iOS-side tools the installer uses (`t4-hfs` shrinks HFS+, `t4-sparseput` writes the Linux partitions) |
| `t4yaftl/` | userspace NAND/LwVM tool used by the `lwvm` stage (based on the n72-linux VSVFL/YAFTL code) |
| `images/mksparse.py` | sparse-image helper for `fill` |
| `app/` | Ip4Boot.app (prebuilt + source), `ip4boot`, `kloader` (from Legacy iOS Kit), `install-app.sh` |
| `app-boot/` | builds the patched iBEC + boot files from Apple's firmware |
| `wifi/` | `wpa_supplicant-ics` (0.6.10 reporting states in ICS numbering) and its patches |
