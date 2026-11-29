# Mainline Linux 6.17 bring-up (n90 tree)

Kernel: linux-apple-n90 (6.17-rc1, Joey Hewitt's S5L8930 support) built with clang:
`make ARCH=arm LLVM=1 s5l8930_defconfig` then this `n90-6.17.config` (adds the USB serial gadget,
simplefb console, devtmpfs). `boot/mainline/zImage-dtb` = zImage + s5l8930-apple-n90.dtb appended.
Loaded at 0x02000000 (low RAM alias) and entered at +0 by the stub. `init` = tiny busybox initramfs
giving a shell on /dev/ttyGS0 (host: /dev/ttyACM0). Goal: base for the open SGX535 GPU driver.
