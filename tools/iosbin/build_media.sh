#!/bin/bash
# Build and ad-hoc sign /usr/lib/libj3media.dylib and /usr/libexec/j3mediad, and patch a copy of Apple's mediaserverd to load the library.
# Usage: build_media.sh <Apple's mediaserverd> <Apple's com.apple.mediaserverd.plist>.  Run tools/iosbin/build.sh once before.
set -euo pipefail
DIR=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$DIR/../.." && pwd); OUT="$ROOT/out/iosbin"
python3 - "$2" > "$OUT/media_names.h" <<'P'
import plistlib, sys
d = plistlib.load(open(sys.argv[1], "rb"))["MachServices"]
print("static const struct { const char *name; int reset; } media_names[] = {")
for k, v in d.items():
    if not (v is True or v == {} or v == {"ResetAtClose": True}):
        sys.exit("unknown setting for " + k)
    print('    { "%s", %d },' % (k, isinstance(v, dict) and bool(v)))
print("};")
P
CC=(clang --target=armv7-apple-ios9.0 -mthumb -Os -Wall -Wextra -Werror -Wno-incompatible-sysroot -fno-stack-protector -fno-builtin -I "$OUT")
LD=(/usr/bin/ld -arch armv7 -ios_version_min 9.0)
"${CC[@]}" -c "$DIR/j3media.c" -o "$OUT/j3media.o"
"${LD[@]}" -dylib -install_name /usr/lib/libj3media.dylib -o "$OUT/libj3media.dylib" "$OUT/j3media.o" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/libj3media.dylib" --ident com.j3.media
"${CC[@]}" -c "$DIR/j3mediad.c" -o "$OUT/j3mediad.o"
"${LD[@]}" -execute -pie -o "$OUT/j3mediad" "$OUT/j3mediad.o" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/j3mediad" --ident com.j3.mediad
python3 "$DIR/patch_sb_probe.py" "$1" -o "$OUT/mediaserverd" --dylib /usr/lib/libj3media.dylib --ident com.apple.mediaserverd
"${CC[@]}" -c "$DIR/j3codec.c" -o "$OUT/j3codec.o"
"${LD[@]}" -bundle -o "$OUT/J3Codec" "$OUT/j3codec.o" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/J3Codec" --ident com.j3.codec
