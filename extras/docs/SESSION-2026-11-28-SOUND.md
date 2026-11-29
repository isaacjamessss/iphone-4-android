# *** SOUND WORKS 2026-11-28 *** (headphones, userspace PIO test)
Recipe (sound/t4-beep.c):
  MCLK=1411200 R0AV=10 IOSREGS=1 PROBE6F=1 PROBETONE=1 SECS=8 /data/local/tmp/t4-beep   -> clean 440 Hz in headphones
1. NCO0 = 1411200 Hz (44.1k x 32) = A4 I2S0 bit clock (A4 is MASTER; BCLK = NCO0 directly).
2. Codec reset (GPIO 0xBFA00038 low 5 ms -> 0x213), unlock 00=99 7e=a6 7f=6b 00=00, 06=ff, then the iOS 6.1.3
   playing-state table (sound/ios-capture, snap-1; 0a=10 MCLK2, 0c=15 codec slave, only mixer 44/45 open), 06=fe.
3. Start I2S0 RIGHT AFTER: TXCOM(+8)=1, +0x410=E8000300, TXCON(+4)=03000081, RXCON(+30)=1000, RXCOM=0, +40=0,
   CLKCON=181 then 1a1, TXCOM=0xC. PIO one packed word per frame (L<<16|R) to +0x10, pace on status bits[11:7] < 12.
   Rate measured 44317 words/s. Codec status 0x6f = 04 when clocked/streaming (00 otherwise) = good health check.
Only NCO 1.4112 MHz gave 6f=04 (2.8224/5.6448/6/11.2896 MHz: 00). The earlier "beep 1" with the same clocks was
silent: suspect ordering (I2S started late / spkr_mute toggling) - the PROBE path is the known-good sequence.
Next: kernel ALSA driver (I2S0 + cdma DMA, DT dma-channels 0x1a @0x84500410) or root PIO daemon + ICS audio HAL.
Speaker route not captured yet (capture again on iOS with headphones out).

## Android audio stack (option 1 = kernel DMA sink + HAL), built 2026-11-28, NOT BOOTED YET
- Kernel: src/iDroid-kernel/drivers/char/t4-audio.c (obj-y in drivers/char/Makefile): misc /dev/t4audio (0666),
  write() S16LE stereo 44.1k -> packed FIFO words (L<<16|R), kthread (SCHED_FIFO) double-buffers 2 x 8192 frames
  via cdma_begin(chan 4, CDMA_FROM_MEM, ..., reg 0x84500410, burst 4, busw 4, pid 0x1a) + cdma_wait.
  read() = stats. Params dma_chan/burst. Build: make O=../kbuild-t4 ARCH=arm CROSS_COMPILE=arm-eabi- zImage,
  then T4_SRC_IMAGE=src/kbuild-t4/arch/arm/boot/Image tools/build-bootkit.py phone -> bootkit/src, copied to
  bootkit/audio (bootkit/wifi untouched).
- Init: /sbin/t4-audio-init.sh (service t4-audio, oneshot, class android) runs t4-beep INITONLY (codec iOS table +
  I2S0 start, leaves it running). Log /dev/t4-audio-init.log.
- HAL: sound/hal/audio_hw_t4.c -> system/lib/hw/audio.primary.appleipodtouch4g.so (links phone bionic libc/liblog).
  Output only, 44.1k s16 stereo, SW volume, latency 400 ms; standby closes fd (kernel zero-pads tail).
- initrd-ics5 + stub-ics5-quiet; `./touch/boot-touch.sh icsa` (now plain `ics`, the default) = ics5 + bootkit/audio.
- Test: adb push sound/tone-440-5s.raw /data/local/tmp/ && adb shell 'cat /data/local/tmp/tone-440-5s.raw > /dev/t4audio; cat /dev/t4audio'
- First icsa boot: driver + init OK, but DMA never ran on chan 4 (h2fmi NAND owns CDMA 4-7, pid 1-4) -> thread stuck in
  cdma_wait. DT dma-channels tuple = <PID, fifo PA, burst<<16|width, index>: i2s0 TX pid 0x1a, burst 4, width 2 (!).
  Fix: dma_chan=30 (module param, /sys/module/t4_audio/parameters/{dma_chan,burst,busw}), new cdma_wait_timeout()
  in apple-cdma.c (1 s, then cdma_cancel). HAL latency 400 -> 50 ms (AudioTrack "Invalid buffer size: minFrameCount
  17408" killed SoundPool). Rebuilt bootkit/audio + initrd-ics5. Debug helpers: t4-beep PEEK=addr:n / POKE=addr=val.

## *** ANDROID MUSIC PLAYS (headphones) 2026-11-28 ***
- Kernel driver switched to hrtimer PIO (CDMA I2S requests never arrive; DCR bit7 0x80 attempt crashed the kernel).
  CONFIG_HIGH_RES_TIMERS=y (hres 1). Params /sys/module/t4_audio/parameters/{period_us=150,fifo_target=11}.
  I2S status level field is 4 bits (16 words reads 0!) -> keep fill target < 16.
- Codec init must be (re)run with I2S running; registers 10/17/1b/24 were found reverted once (codec drift?) -> rerun
  /sbin/t4-audio-init.sh if silent.
- RATE: TXCON 0x03000081 = 2 words/frame -> packed frames played 2x fast. TXCON 0x03000001 = 1 packed word
  (L<<16|R) per frame at 44.1k with NCO0 1.4112 MHz -> NORMAL SPEED (user confirmed). Baked into t4-audio-init.sh.
- Still: crackly / low quality (TODO after speaker), speaker route not captured.
- SPEAKER capture (iOS, headphones out, music on speaker): diff vs HP: 07 c7->ce, 1b 7c->5f, 1c ff->00, 21 34->00,
  22 vol, 44/45 00->3f (HP mixer muted), 67 3f->00 (speaker mixer open), 6f 04->84 (bit7 = headphones absent!).
  t4-beep SPK=1 applies it; SPKMUTE=212/213 drives spkr_mute GPIO 0x284. File ios-capture/codec-speaker-music.txt.

## State at end of 2026-11-28 (initrd-ics5 + bootkit/audio = `./touch/boot-touch.sh icsa`)
- HEADPHONES: Android Music plays at normal speed via HAL -> /dev/t4audio (hrtimer PIO) -> I2S0 TXCON 0x03000001.
  Quality crackly/low (TODO). Default route at boot = hp (/sbin/t4-audio-init.sh [hp|spk]; manual switch
  `adb shell /sbin/busybox sh /sbin/t4-audio-route.sh spk`).
- Codec writes are flaky (some regs revert / don't stick): t4-beep IOSREGS now verifies + rewrites (up to 6 passes).
- SPEAKER: SPK=1 table (iOS capture) + optional SPKMUTE (GPIO 0x284) / SPKHID (hidden 7e/7f amp seq). Audible
  twice, not reproducible. 0x6f bit7 (0x80) = speaker amp driving (iOS speaker playback 0x84), bit2 (0x04) =
  signal/streaming. Sweep: bit7 in 2/8 inits, no consistent variant -> something not captured (PMU speaker
  rail? Mikey? amp enable timing). 0x6f is NOT a jack detect; real jack sense = Mikey CD3282 @ i2c 0x39 (TODO).
- CDMA path abandoned for now (I2S never raised requests; DCR bit7 0x80 attempt crashed kernel).
- Debug: t4-beep RDREG=06,07,6f (read-only, safe while streaming), PEEK/POKE, FIFOCAP. I2S status level field
  is 4 bits (wraps at 16).

## *** SPEAKER WORKS 2026-11-29 *** (user confirmed)
Fix = ORDER: the speaker amp only starts if enabled while I2S audio is already streaming.
  1. t4-beep IOSREGS SPK=1 SPKDEFER=1 SPKMUTE=213: speaker table but 07=c7 (speaker power off), 67 left 3f.
  2. stream silence into /dev/t4audio (dd if=/dev/zero ... &), 150 ms.
  3. WREG=07=ce,d500,67=00,d200 (speaker power on, 0.5 s, speaker mixer open, 0.2 s).
  Result: codec 0x6f = 0x84 (amp driving + signal) in 12/12 trials (all-at-once: 2/8). 67-before-07 or short
  delays give 0x80 only (amp on, no signal) -> use the 500/200 ms version.
Boot default route = speaker (/sbin/t4-audio-init.sh). Headphones: adb shell /sbin/busybox sh /sbin/t4-audio-route.sh hp
(back: ... spk). initrd-ics5 rebuilt; boot with ./touch/boot-touch.sh icsa.
TODO: jack detect (Mikey CD3282 @0x39) for auto switching; crackle/quality; CDMA DMA instead of hrtimer PIO.
- 2026-11-29: cleanup - only initrd-ics5 (ics, default) and initrd-wifi10 (wifi/gb) + their stubs and kits (bootkit/audio, bootkit/wifi) remain; old initrds/stubs/kits deleted (1 GB). boot-touch.sh simplified (ics|wifi). docs/HOW-TO-BOOT.md. Boot verified 2026-11-29.

## Jack detection (2026-11-29)
- Sense = GPIO 0x2c (pad reg 0xBFA0002C) bit0: 1 = headphones plugged (found by diffing codec/Mikey/GPIO snapshots).
- Codec routing: t4-jack service (init.rc) = `/sbin/busybox env JACKD=1 /sbin/t4-beep`: polls every 200 ms,
  3-sample debounce, runs /sbin/t4-audio-route.sh hp|spk (unsetenv JACKD before system() - inherited env made
  every child a daemon once). Verified live: plug -> hp ~2 s, unplug -> spk.
- Android awareness: kernel t4-audio registers switch "h2w" (/sys/class/switch/h2w/state: 2 = headphones, 0 = none),
  polled by delayed_work every 200 ms -> WiredAccessoryObserver/AudioService (music pauses on unplug).
  Built into bootkit/audio + initrd-ics5 (log now overwritten per switch). h2w NOT BOOTED YET.
- CORRECTION 2026-11-29: GPIO 0x2c (pad 0x103) is NOT the jack - DT: baseband `function-reset_det` = GPIO 0x103.
  It toggles on its own (modem resets, no baseband driver); the earlier "plug" correlation was coincidence and
  the t4-jack daemon switched routes randomly. Removed: init.rc back to oneshot `t4-audio-init.sh spk`; kernel h2w
  polling disabled (t4_audio.jack_poll=0). Real headset sense = Mikey CD3282 (i2c 0x39, DT headset-sense=2,
  IRQ -> PMU GPIO8 'mikey'). Static Mikey regs 0x00-0x3f and codec/PMU regs showed no plug difference -> Mikey
  likely needs configuration (reverse its setup from the iOS kexts / capture via iokreg like the codec). TODO.
  Tools: t4-beep JACKSNAP=1 (codec+Mikey+PMU+GPIO snapshot), PMUIRQ=N (poll PMU 0x00-0x0f + Mikey 0x00-0x0f).
- JACK, iOS side (2026-11-29, captures in sound/ios-capture/jack/): iOS codec driver properties HPDetect / MicDetect /
  ButtonDetect / DetectConfidence follow the plug (in: true/true/SingleButton/NoneWillNotify; out: false/false/
  Detached/Complete). Codec regs only change 0x1c/0x22 (reaction, not sense). No other IOKit-visible value changes.
  AppleCD3282Mikey (disasm saved): write(reg,val) helper 0x80a75f98 (IIC op 2, 1-byte reg + 1-byte val);
  mode select 0x80a76214 writes Mikey REG 1 = {0x00, 0x34, 0x36, 0x3c}[mode]; reads of regs 0x0a / 0x0c nearby
  (status/button). DT: headset-sense = 2, function-interrupt_config, IRQ -> PMU GPIO8. On Android Mikey reg1 reads
  0x2d (unconfigured?) -> NEXT: on Android write Mikey reg1 = 0x34/0x36/0x3c, read regs 0x00-0x0f in vs out.
  (t4-beep: I2C addr8 0x72 = Mikey; JACKSNAP / PMUIRQ modes.) adb reboot does not restart this kernel (TODO).
- AUDIO OUTPUT APP (2026-11-29): sound/app (MainActivity.java, build.sh: SDK build-tools 37 + android-36 jar + JDK 8,
  d8 --min-api 14, aapt, v1-signed debug key) -> AudioRoute.apk, preinstalled as /system/app/AudioRoute.apk.
  Buttons Speaker/Headphones write "spk"/"hp" to FIFO /dev/t4-audio-ctl (0666); root service t4-audio-ctl
  (/sbin/t4-audio-ctl.sh) runs /sbin/t4-audio-route.sh. Status from /dev/t4-audio-route. Manual stop-gap until
  jack detection works.

## AUDIO STATUS 2026-11-29: ~70% complete (user's call)
Works: speaker + headphones (manual switch: Audio Output app / t4-audio-route.sh), Android Music/system sounds via HAL,
44.1 kHz correct speed, resampler af.resampler.quality=3, kernel hrtimer PIO driver 80 us / fill 15 (user: "a lot better").
Measured on the running ics5 build (3.8 min, 10M frames): maxgap 296 us (< ~340 us FIFO cushion), gaps all < 300 us,
starved 10 == ring underruns 10 -> timer lateness is NOT the cause. Remaining issues:
  1. occasional skips when the UI is busy = AudioFlinger/mediaserver late (ring underruns, ~10 per 4 min)
  2. micro-skips every 1-2 s (user, always present) -> NOT starvation (counters too low); suspect lost samples
     (FIFO overflow via the 4-bit level field ambiguity / status latency) or upstream. Not yet explained.
Remaining work (the other 30%):
  - REAL DRIVER: CDMA DMA (I2S pid 0x1a, DT burst 4 width 2): engine prefetches one burst then waits for I2S requests
    that never come; iOS sets DCR bit7 0x80 (handshake) -- live poke crashed the kernel (DAR register keeps 24 bits:
    0x00500410 -> maybe RAM writes at PA 0x500410). Read AppleCDMA/AppleSamsungI2S start path properly before retrying.
  - jack detection (Mikey CD3282: mode reg1 0x34/36/3c accepted, status not yet found; PMU GPIO8 IRQ path).
  - Gingerbread port (C++ libaudio.so), microphone input.

## Initrd size limit FIXED (2026-11-29)
- Old limit: initrd at 0x09000000 must end before the framebuffer 0x0F700000 (~103 MB compressed).
- New: tools/build-t4stub.py T4_INITRD_ADDR (default 0x09000000, byte-identical stubs); boot-touch.sh per-mode IA/ST.
  `icshi` = ics5 initrd at 0x10000000 (above the fb; openiboot lives ~0x1FF00000 -> ~240 MB window) on bootkit/kk:
  VERIFIED boot_completed, MemTotal 513216 kB, MemFree 271 MB. xz initrds supported (stub uses lzma for RD_KB).
- bootkit/kk kernel = audio kernel + CONFIG_RD_XZ + CONFIG_SQUASHFS(_XZ) + CONFIG_BLK_DEV_LOOP (.config.pre-kk = before).
- KitKat 4.4.2 (SDK armeabi-v7a-19_r05): kk/system stripped 253 -> 194 MB (104 MB gzip): apps (Email, Exchange, Mms,
  Dialer, cameras, recorders, dev tools, CustomLocale, SdkSetup, test apps, Protips, CJK IMEs, PicoTts+tts), MTLmr3m font,
  goldfish/ranchu HALs + GL emulation libs (egl.cfg "0 0 android"); Launcher2 wallpapers -> 1x1 jpgs (default wallpaper is
  framework-res), LatinIME non-English dicts emptied; both re-signed (sound/app/debug.keystore, v1). kk/ramdisk = KK init.
  NEXT: kk/root (ics/root base + KK init/init.rc merge + kk/system), initrd-kk1 @0x10000000, `boot-touch.sh kk`.

## *** KITKAT 4.4.2 BOOTS (boot_completed) 2026-11-29 *** (`./touch/boot-touch.sh kk` = initrd-kk3 @0x10000000, bootkit/kk)
kk/root = ics/root base + KK init (android-init), KK healthd, fakevold v2 (JB+ sequence-numbered protocol), KK
ueventd + ours, default.prop (low_ram, mainkeys=0, resampler 3), zygote without the ICS LD_PRELOAD shim, kk/system
(stripped) + our Wi-Fi/lights/keys/AudioRoute. Fixes found on the way:
 1. KK libEGL skips libGLES_android.so unless emulator -> copy as libGLES_t4soft.so (software GL ES 1.0).
 2. KK netd needs init socket "mdns" (else exits; system_server loops "Connection refused").
 3. KK sched_policy uses /dev/cpuctl/apps + apps/bg_non_interactive (ICS layout -> IllegalArgumentException in
    setThreadPriority, system_server dies). Dirs must be 0755 (init mkdir default).
 4. media group mediadrm, drm group drm. Stale Launcher2/LatinIME .odex removed (re-signed APKs).
Not yet on KK: sound (needs audio HAL API 2.0), Wi-Fi/brightness/keys untested. Tools: tools/gen-meta.py.
- 2026-11-29: initrd-kk4 = kk3 + SdkSetup (Home), t4-kk-settings (provisioned + 0.5x animations), /storage/sdcard layout + fakevold path arg. Wi-Fi (needs wpa_supplicant 2.x) and sound (audio HAL API 2.0) still TODO. NOT BOOTED.
