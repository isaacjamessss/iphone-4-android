#!/system/bin/sh
# ICS /system/bin/sh has no [ / test: re-run under busybox ash.
case "$T4BB" in "") T4BB=1 exec /sbin/busybox sh "$0" "$@";; esac
# select LatinIME so the soft keyboard works (see init.rc t4-ime)
sleep 3
/system/bin/ime set com.android.inputmethod.latin/.LatinIME
