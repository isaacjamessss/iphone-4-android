# How to boot Android on the iPhone 4 (n92ap) — RAM boot, nothing is written to the phone

Android runs entirely from RAM. iOS stays installed on the phone; a normal reboot (hold power + home,
or just power off/on) always goes back to iOS. To get Android again you repeat the steps below.

## What to boot

| Command (from the project folder)   | What you get |
|-------------------------------------|--------------|
| `./touch/boot-touch.sh ics` (or no argument) | **Current best.** Android 4.0.2 ICS + **sound** (speaker by default; headphones via one adb command - no automatic jack switch yet) + Wi-Fi + brightness + screen off + nav bar. initrd-ics5 on kernel kit `bootkit/audio`. |
| `./touch/boot-touch.sh kk`          | Android 4.4.2 KitKat (initrd-kk4). Work in progress: no sound or Wi-Fi yet. |
| `./touch/boot-touch.sh ml`          | Mainline Linux 6.17 (bring-up). Kernel log on screen; shell over USB: `picocom /dev/ttyACM0`. |
| `./touch/boot-touch.sh wifi`        | Android 2.3.7 Gingerbread (initrd-wifi10): Wi-Fi, brightness, screen off. **No sound yet** (Gingerbread uses a different, C++ audio library; not ported). |

Project folder: `~/Desktop/1125262206/iphone33-android`

## Steps (about 50 seconds from DFU to Android)

1. Plug the phone into the PC with USB.
2. Put it in **DFU mode**: hold **power + home** for 10 s, release **power** but keep holding **home**
   for another ~10 s. The screen stays **black** (if you see the Apple logo or a "connect to iTunes"
   picture, start over). `lsusb` shows `05ac:1227 Apple ... DFU`.
3. In a terminal:
   ```
   cd ~/Desktop/1125262206/iphone33-android
   sudo ./touch/boot-touch.sh ics
   ```
   (sudo password: 0000. The script uploads the bootloader, kernel and Android image over USB and
   prints `[t+Ns]` progress. A `Segmentation fault` from `oibsend.py` right after `sending: go` is
   harmless - the phone has already jumped to the kernel.)
4. The rainbow / Android logo appears; the launcher is up ~30 s later. `adb devices` shows `T4RAMADB01`.

## If it hangs or crashes

- Phone frozen, black or stuck on the logo: force it off (hold power + home ~10 s until the screen goes
  off), then go straight back to DFU (step 2) and boot again. Nothing is lost - it is RAM only
  (files pushed to /sdcard are also RAM only and disappear on reboot).
- Script stuck at "waiting for openiboot": unplug/replug USB, put the phone back in DFU, rerun.
- If `ics` keeps failing, boot `wifi` (Gingerbread, older kernel without the sound driver) to rule out the sound kernel.

## Sound controls (ICS build)

Sound starts on the **speaker**. There is no automatic headphone detection yet (the headset sense chip,
Mikey CD3282, is not driven yet). Switch with the **Audio Output** app in the app drawer (Speaker /
Headphones buttons), or over adb:
```
adb shell /sbin/busybox sh /sbin/t4-audio-route.sh spk   # force speaker
adb shell /sbin/busybox sh /sbin/t4-audio-route.sh hp    # force headphones
adb shell cat /dev/t4audio                                # driver stats (frames / underruns)
adb shell cat /dev/t4-audio-init.log                      # last codec init log
```
If sound ever goes silent, rerun the route command above (it re-initialises the codec).
Details / register recipe: docs/SESSION-2026-11-28-SOUND.md.

## Putting music on the phone

```
adb push song.mp3 /sdcard/
adb shell am broadcast -a android.intent.action.MEDIA_MOUNTED -d file:///mnt/sdcard   # media scan
```
Then open Music. (/sdcard is in RAM: re-push after every boot.)

## Rebuilding (developer notes)

- Kernel: `cd src/iDroid-kernel && PATH=../arm-eabi-4.8/bin:$PATH make O=../kbuild-t4 ARCH=arm CROSS_COMPILE=arm-eabi- zImage`,
  then `T4_SRC_IMAGE=src/kbuild-t4/arch/arm/boot/Image python3 tools/build-bootkit.py phone` and copy
  `bootkit/src/{zImage,kcaves.bin,stub.bin}` to `bootkit/audio/`.
- ICS initrd: edit `ics/root/`, then
  `python3 tools/mkinitrd.py ics/root touch/initrd-ics5.bin ics/system-meta.txt system` and
  `QUIET=1 T4_MEM_MB=512 T4_INITRD=touch/initrd-ics5.bin python3 tools/build-t4stub.py touch/stub-ics5-quiet.bin`
  (the stub must be rebuilt whenever the initrd size changes).
- Audio HAL: `sound/hal/build.sh` -> copy to `ics/root/system/lib/hw/`. Codec tool: `sound/t4-beep.c`
  (zig cc ... see header) -> `ics/root/sbin/t4-beep`.
