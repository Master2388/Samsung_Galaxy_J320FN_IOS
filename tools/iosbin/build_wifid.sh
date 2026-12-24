#!/bin/bash
# Build and ad-hoc sign /usr/lib/libj3wifid.dylib, and patch copies of Apple's wifid, Preferences, MobileSafari, MobileNotes, accountsd, geod and Maps (arguments) to load it.
# Run tools/iosbin/build_probe.sh once before: it makes the stubs in out/iosbin.
set -euo pipefail
DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$DIR/../.." && pwd)
OUT="$ROOT/out/iosbin"
clang --target=armv7-apple-ios9.0 -mthumb -Os -Wall -Werror -Wno-incompatible-sysroot -fno-stack-protector -fno-builtin \
    -c "$DIR/j3wifid.c" -o "$OUT/j3wifid.o"
/usr/bin/ld -arch armv7 -ios_version_min 9.0 -dylib -install_name /usr/lib/libj3wifid.dylib -o "$OUT/libj3wifid.dylib" \
    "$OUT/j3wifid.o" "$OUT/libobjc_stub.dylib" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/libj3wifid.dylib" --ident com.j3.wifid
python3 "$DIR/patch_sb_probe.py" "$1" -o "$OUT/wifid" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.wifid
python3 "$DIR/patch_sb_probe.py" "$2" -o "$OUT/Preferences" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.Preferences
python3 "$DIR/patch_sb_probe.py" "$3" -o "$OUT/MobileSafari" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.mobilesafari
python3 "$DIR/patch_sb_probe.py" "$4" -o "$OUT/MobileNotes" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.mobilenotes
python3 "$DIR/patch_sb_probe.py" "$5" -o "$OUT/accountsd" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.accountsd
python3 "$DIR/patch_sb_probe.py" "$6" -o "$OUT/geod" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.geod
python3 "$DIR/patch_sb_probe.py" "$7" -o "$OUT/Maps" --dylib /usr/lib/libj3wifid.dylib --ident com.apple.Maps
