#!/usr/bin/env bash
# build.sh -- t4yaftl: n72-linux VSVFL+YAFTL core (GPL-2.0) + iPhone 4 debugfs backend, static ARM.
# Also builds a host (x86) copy, t4yaftl-host, for a compile/selftest check.
set -euo pipefail
cd "$(dirname "$0")"
SRC=(t4-vsvfl.c n72-yaftl-core.c aes.c host.c)
W=(-Wall -Wno-unused-function)
zig cc -target arm-linux-musleabihf -mcpu=cortex_a8 -O2 "${W[@]}" -static -o t4yaftl "${SRC[@]}"
zig cc -O1 -g "${W[@]}" -o t4yaftl-host "${SRC[@]}"
echo built t4yaftl
