#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export ADB_LIBUSB=${ADB_LIBUSB:-1}
BOOT_BYTES=67108864
LOG_BYTES=65536
LOG_OFFSET=$((BOOT_BYTES - LOG_BYTES))
boot=$(adb shell 'for p in /dev/block/bootdevice/by-name/boot /dev/block/by-name/boot /dev/block/platform/*/by-name/boot /dev/block/platform/*/*/by-name/boot; do [ -e "$p" ] && echo "$p" && break; done' | tr -d '\r')
[ -n "$boot" ] || { echo "boot partition not found" >&2; exit 1; }
actual=$(adb shell "blockdev --getsize64 '$boot'" | tr -d '\r')
[ "$actual" = "$BOOT_BYTES" ] || { echo "unexpected boot size: $actual (expected $BOOT_BYTES)" >&2; exit 1; }
[ "$LOG_OFFSET" -gt 0 ] || exit 1
printf 'boot=%s\nboot_bytes=%s\nlog_offset=%s\nlog_bytes=%s\n' "$boot" "$actual" "$LOG_OFFSET" "$LOG_BYTES"
