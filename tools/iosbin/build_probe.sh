#!/bin/bash
# Build and ad-hoc sign the temporary Run 128 SpringBoard diagnostic dylib.
# Depends on out/iosbin/libSystem.B.dylib from tools/iosbin/build.sh.
set -euo pipefail
DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$DIR/../.." && pwd)
OUT="$ROOT/out/iosbin"
mkdir -p "$OUT"

CFLAGS=(--target=armv7-apple-ios9.0 -mthumb -Os -Wall -Werror -Wno-incompatible-sysroot -fno-stack-protector -fno-builtin)
LDFLAGS=(-arch armv7 -ios_version_min 9.0)

cat > "$OUT/probe_objc_stub.c" <<'STUB'
void objc_msgSend(void){}
void *objc_getClass(const char *n){(void)n;return 0;}
void *object_getClass(void *o){(void)o;return 0;}
void *class_getSuperclass(void *c){(void)c;return 0;}
const char *class_getName(void *c){(void)c;return 0;}
void *sel_registerName(const char *n){(void)n;return 0;}
void *class_getInstanceMethod(void *c, void *s){(void)c;(void)s;return 0;}
void *class_getClassMethod(void *c, void *s){(void)c;(void)s;return 0;}
void *method_getImplementation(void *m){(void)m;return 0;}
void *method_setImplementation(void *m, void *i){(void)m;(void)i;return 0;}
void *class_getInstanceVariable(void *c, const char *n){(void)c;(void)n;return 0;}
long ivar_getOffset(void *i){(void)i;return 0;}
const char *ivar_getTypeEncoding(void *i){(void)i;return 0;}
void *object_getIvar(void *o, void *i){(void)o;(void)i;return 0;}
STUB
clang "${CFLAGS[@]}" -Wno-incompatible-sysroot -c "$OUT/probe_objc_stub.c" -o "$OUT/probe_objc_stub.o"
/usr/bin/ld "${LDFLAGS[@]}" -dylib -install_name /usr/lib/libobjc.A.dylib -o "$OUT/libobjc_stub.dylib" "$OUT/probe_objc_stub.o" "$OUT/libSystem.B.dylib"

clang "${CFLAGS[@]}" -c "$DIR/j3probe.c" -o "$OUT/j3probe.o"
/usr/bin/ld "${LDFLAGS[@]}" -dylib -install_name /usr/lib/libj3probe.dylib -o "$OUT/libj3probe.dylib" "$OUT/j3probe.o" "$OUT/libobjc_stub.dylib" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/libj3probe.dylib" --ident com.j3.probe
ls -l "$OUT/libj3probe.dylib"
