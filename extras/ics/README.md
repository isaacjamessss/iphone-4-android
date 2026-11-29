# Android 4.0.2 (ICS) on the iPhone 4 - port notes

System = Android SDK Platform 4.0 r2 `armeabi-v7a` system image (4.0.2 ICS_MR0 sdk-eng), extracted with
`tools/unyaffs2.py` (YAFFS2 2048+64, keeps owners/modes), ICS `init` as `/android-init`, our T4-style preinit,
scripts, GB static adbd and the same source kernel as the Wi-Fi build. Initrd built with
`tools/mkinitrd.py root out.bin system-meta.txt system` (81 MB gz / 151 MB raw, needs the 512 MB stub).

Fixes needed on top of the GB setup:

- **SurfaceFlinger fb sleep/wake**: ICS has no console fallback and blocks reading
  `/sys/power/wait_for_fb_sleep|wake`. Missing -> EBADF busy loop that floods the log, starves the CPU and gets
  system_server watchdog-killed. `sbin/t4-sys-power.sh` makes both FIFOs (blocking read = display awake).
- **Battery**: BatteryService JNI refuses to register without `/sys/class/power_supply`. `sbin/t4-fake-battery.sh`
  puts a tmpfs over `/sys/class` (real class dirs bound back) with fake ac/usb/battery. `sbin/t4-battery.sh` fills
  them from the PMU (0x8E/0x8D = battery mV, 0x07 bit 3 = USB power; rough Li-ion curve) every 30 s and sends a
  fake kernel uevent with `sbin/t4-uevent.c` so BatteryService re-reads.
- **Buttons**: kernel sends Home = KEY_ENTER, Power = KEY_ESC; `system/usr/keylayout/t4-ram-keys.kl` maps them
  (ICS otherwise falls back to Generic.kl: Home acts like Enter).
- **Nav bar**: `qemu.hw.mainkeys=0` in default.prop -> on-screen Back/Home/Recents (the phone has no Back key).
- **Wi-Fi**: `system/etc/permissions/android.hardware.wifi.xml` (SDK image lacks the feature -> no Wi-Fi in
  Settings); init.rc creates `/data/system/wpa_supplicant`; the ICS HAL forces `ctrl_interface=eth0` into the conf
  on every start, so `system/bin/wpa_supplicant` is a wrapper that rewrites it to
  `DIR=/data/system/wpa_supplicant GROUP=1010` and execs the real `wpa_supplicant-a4`; `dhcpcd_eth0` is
  `dhcpcd -ABKL` (ICS appends `-h <host> eth0` itself). DNS goes through netd's `dnsproxyd` socket.
- **Brightness**: ICS `ro.hardware` is `appleipodtouch4g` (GB: `apple`), so the lights HAL is also installed as
  `lights.appleipodtouch4g.so`. Brightness floor raised (Android's minimum was nearly black).
- **Shell**: ICS `/system/bin/sh` has no `[`/`test` and toolbox has no `cp`; our scripts re-exec under
  `/sbin/busybox sh`.
- **JIT on** (`dalvik.vm.execution-mode=int:jit`), Dalvik heap 128m / growth limit 48m.
- Removed apps: Camera, SoundRecorder, Development (Dev Tools), CustomLocale; plus TTS voices, srec, CJK IMEs.

Not working: sound (no A4 audio driver yet), camera, GPS, cellular.
