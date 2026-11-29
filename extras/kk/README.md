# Android 4.4.2 KitKat (work in progress)

System = SDK 4.4.2 armeabi-v7a image, stripped (253 -> 194 MB). Image too big for git: `boot.sh kk`
downloads `initrd-kk.bin` from the kk4 release. Loaded at 0x10000000 (kernel with xz/squashfs/loop).
Fixes vs stock: libGLES_android renamed libGLES_t4soft.so, netd mdns socket, /dev/cpuctl/apps cgroups,
/storage/sdcard + fakevold (JB+ sequence-numbered protocol), SdkSetup kept (Home needs provisioning),
t4-kk-settings.sh (provisioned flags, 0.5x animations).
TODO: wpa_supplicant 2.x (scan results), audio HAL API 2.0 (sound).
