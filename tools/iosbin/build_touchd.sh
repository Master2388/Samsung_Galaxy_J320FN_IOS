#!/bin/bash
# Build and ad-hoc sign j3touchd.  Run tools/iosbin/build.sh first (libSystem stub).
set -euo pipefail
DIR=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$DIR/../.." && pwd); OUT="$ROOT/out/iosbin"
CFLAGS=(--target=armv7-apple-ios9.0 -mthumb -Os -Wall -Werror -Wno-incompatible-sysroot -fno-stack-protector -fno-builtin)
LDFLAGS=(-arch armv7 -ios_version_min 9.0)
stub() { # name install_name symbols...
    local n=$1 path=$2 s; shift 2
    for s in "$@"; do case $s in k*) echo "int $s;";; *) echo "void $s(void){}";; esac; done > "$OUT/$n.c"
    clang "${CFLAGS[@]}" -c "$OUT/$n.c" -o "$OUT/$n.o"
    /usr/bin/ld "${LDFLAGS[@]}" -dylib -install_name "$path" -o "$OUT/$n.dylib" "$OUT/$n.o" "$OUT/libSystem.B.dylib"
}
clang "${CFLAGS[@]}" -c "$DIR/j3touchd.c" -o "$OUT/j3touchd.o"
SYMS=$(nm -u "$OUT/j3touchd.o" | sed 's/^ *U *//;s/^_//')
stub iokit_stub /System/Library/Frameworks/IOKit.framework/Versions/A/IOKit $(echo "$SYMS" | grep -E '^k?IO')
stub cf_stub /System/Library/Frameworks/CoreFoundation.framework/CoreFoundation $(echo "$SYMS" | grep -E '^k?CF')
/usr/bin/ld "${LDFLAGS[@]}" -execute -pie -o "$OUT/j3touchd" "$OUT/j3touchd.o" "$OUT/iokit_stub.dylib" "$OUT/cf_stub.dylib" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/j3touchd" --ident com.j3.touchd --ent "$DIR/j3touchd.ent"
