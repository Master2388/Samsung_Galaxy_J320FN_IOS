#!/bin/bash
# Restore the iOS var volume (first 1 GiB of userdata) from a known-good pull.
#
# Usage: tools/restore_var.sh GOOD.img.gz BACKUP.img.gz
#
# Needs the phone in TWRP.  Saves the current var to BACKUP first, then writes
# only the 4 KiB blocks that differ and reads them back (j3flash_diff.py).
# WRITES TO THE PHONE: everything iOS saved to var after GOOD was pulled is lost.
set -euo pipefail
[ $# -eq 2 ] || { sed -n '2,8p' "$0" >&2; exit 2; }
ROOT=$(cd "$(dirname "$0")/.." && pwd)
GOOD=$1 BACKUP=$2
DEV=/dev/block/platform/sdio_emmc/by-name/userdata
BLOCKS=262144
SIZE=$((BLOCKS * 4096))
[ -f "$GOOD" ] || { echo "no such file: $GOOD" >&2; exit 1; }
[ ! -e "$BACKUP" ] || { echo "refusing to overwrite $BACKUP" >&2; exit 1; }
[ "$(adb get-state </dev/null)" = recovery ] || { echo "phone is not in TWRP" >&2; exit 1; }
MOUNTS=$(adb shell mount </dev/null)
if grep -qE 'userdata| /data ' <<<"$MOUNTS"; then
    echo "userdata is mounted, stopping" >&2; exit 1
fi
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
gzip -dc "$GOOD" > "$TMP/good.img"
[ "$(wc -c < "$TMP/good.img")" -eq "$SIZE" ] || { echo "$GOOD is not a 1 GiB var image" >&2; exit 1; }
adb exec-out "dd if=$DEV bs=4096 count=$BLOCKS 2>/dev/null" </dev/null | gzip -1 -c > "$BACKUP"
gzip -dc "$BACKUP" > "$TMP/now.img"
[ "$(wc -c < "$TMP/now.img")" -eq "$SIZE" ] || { echo "backup is incomplete, nothing written" >&2; exit 1; }
echo "current var saved to $BACKUP"
python3 "$ROOT/tools/j3flash_diff.py" userdata "$TMP/now.img" "$TMP/good.img" </dev/null
echo "var restored from $GOOD"
