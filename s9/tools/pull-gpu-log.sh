#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:?usage: tools/pull-gpu-log.sh OUTPUT}
export ADB_LIBUSB=${ADB_LIBUSB:-1}
adb wait-for-recovery
boot=$(adb shell 'for p in /dev/block/bootdevice/by-name/boot /dev/block/by-name/boot /dev/block/platform/*/by-name/boot /dev/block/platform/*/*/by-name/boot; do [ -e "$p" ] && echo "$p" && break; done' | tr -d '\r')
[ -n "$boot" ] || { echo "boot partition not found" >&2; exit 1; }
adb shell "dd if='$boot' of=/tmp/s9-gpu-log.raw bs=4096 skip=16368 count=16 2>/dev/null"
adb pull /tmp/s9-gpu-log.raw "$out.raw" >/dev/null
sha256sum "$out.raw" | tee "$out.raw.sha256"
python3 -I tools/read-gpu-log.py "$out.raw"
