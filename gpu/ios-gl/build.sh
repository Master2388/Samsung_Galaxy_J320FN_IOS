#!/bin/bash
# Build and ad-hoc sign Mali400GLDriverEX.bundle and j3gltest for iOS 9 with the Mac's own clang and ld.
# Same recipe as gpu/ios-gl/build.sh in square3ang/m0xnu (GPL-3.0).  Run build_mesa.sh first.
set -euo pipefail
cd "$(dirname "$0")/../.."
D=gpu/ios-gl; OUT=out/ios-gl; STUB=$OUT/stubs; B=$OUT/Mali400GLDriverEX.bundle; M=out/mesa-ios9; ML=out/mesa-lima
mkdir -p "$STUB" "$B"
CF=(--target=armv7-apple-ios9.0 -mcpu=cortex-a7 -mfpu=neon -mthumb -O2 -DNDEBUG -Wall -Werror -Wno-incompatible-sysroot -fno-stack-protector)
LF=(-arch armv7 -ios_version_min 9.0)
stub() { # name install_name symbols...
    local n=$1 path=$2 s deps=(); shift 2
    [ "$n" = System ] || deps=("$STUB/System.dylib")
    for s in "$@"; do case $s in kIO*|mach_task_self_) echo "int $s;";; dyld_stub_binder) ;; *) echo "void $s(void){}";; esac; done > "$STUB/$n.c"
    [ "$n" = System ] && echo '__asm__(".align 2\n.globl dyld_stub_binder\ndyld_stub_binder:\n bx lr\n");' >> "$STUB/$n.c"
    clang "${CF[@]}" -fno-builtin -c "$STUB/$n.c" -o "$STUB/$n.o"
    ld "${LF[@]}" -dylib -install_name "$path" -o "$STUB/$n.dylib" "$STUB/$n.o" ${deps[@]+"${deps[@]}"} "$STUB/libsystem_kernel.dylib"
}
need() { nm -u "$@" 2>/dev/null | sed -n 's/^ *U *_//p;s/^_//p' | sort -u; }
IOKIT=/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit

clang "${CF[@]}" -c $D/j3gltest.c -o $OUT/j3gltest.o
SYMS=$(need $OUT/j3gltest.o)
stub System /usr/lib/libSystem.B.dylib $(grep -v '^k\{0,1\}IO' <<< "$SYMS")
stub IOKit $IOKIT $(grep '^k\{0,1\}IO' <<< "$SYMS")
ld "${LF[@]}" -execute -pie -o $OUT/j3gltest $OUT/j3gltest.o $STUB/IOKit.dylib $STUB/System.dylib
python3 tools/codesign.py $OUT/j3gltest --ident com.j3.gltest > $OUT/j3gltest.cdhash
[ "${1:-}" = test ] && exit 0

for f in mali_gld.c pvrtc.c gl_tramp.S; do clang "${CF[@]}" -c $D/$f -o $OUT/${f%.*}.o; done
CC="$D/toolchain/ios9-cc -O2 -DNDEBUG -Wall -Werror -fno-stack-protector"
$CC -I$ML/include -I$ML/include/drm-uapi -c $D/drm_mali.c -o $OUT/drm_mali.o
$CC -DHAVE_FUNC_ATTRIBUTE_UNUSED -DHAVE_FUNC_ATTRIBUTE_PACKED -DMESA_DEBUG=0 -DHAVE_LIMA -DBUILDING_MESA -DHAVE_PTHREAD \
  -DHAVE_STRUCT_TIMESPEC -DHAVE_OPENGL=0 -DHAVE_OPENGL_ES_1=1 -DHAVE_OPENGL_ES_2=1 \
  -I$M/src/mesa -I$ML/src/mesa -I$M/include -I$ML/include -I$M/src -I$ML/src -I$ML/src/gallium/include \
  -I$ML/src/gallium/drivers/lima -I$M/src/gallium/auxiliary -I$ML/src/gallium/auxiliary \
  -I$M/src/mesa/glapi/glapi/gen -I$M/src/util -I$M/src/compiler/nir -c $D/gles_mesa.c -o $OUT/gles_mesa.o
OBJ=($OUT/{mali_gld,pvrtc,gles_mesa,gl_tramp,drm_mali}.o)
LIB=($M/src/gallium/drivers/lima/liblima.a $M/src/panfrost/shared/libpanfrost_shared.a
  $M/src/gallium/auxiliary/libgallium.a $M/src/mesa/libmesa.a $M/src/mesa/glapi/shared-glapi/libglapi.a
  $M/src/compiler/glsl/libglsl.a $M/src/compiler/glsl/glcpp/libglcpp.a $M/src/compiler/spirv/libvtn.a
  $M/src/compiler/nir/libnir.a $M/src/compiler/libcompiler.a $M/src/util/libmesa_util.a
  $M/src/util/blake3/libblake3.a $M/src/c11/impl/libmesa_util_c11.a)
# First link shows what is needed from iOS; the stubs then say which library has it.
ld "${LF[@]}" -bundle -undefined dynamic_lookup -dead_strip -o $OUT/pass1 "${OBJ[@]}" "${LIB[@]}" $STUB/System.dylib
SYMS=$(nm -u $OUT/pass1 | awk '{print $1}' | sed 's/^_//' | sort -u)
echo "$SYMS" > $OUT/bundle.needs
pick() { grep -E "$1" <<< "$SYMS" || true; }
stub IOKit $IOKIT $(pick '^k?IO[CORSM]' | grep -v '^IOSurface')
stub IOSurface /System/Library/PrivateFrameworks/IOSurface.framework/IOSurface $(pick '^IOSurface')
stub CoreFoundation /System/Library/Frameworks/CoreFoundation.framework/CoreFoundation $(pick '^CF')
stub objc /usr/lib/libobjc.A.dylib $(pick '^(objc_|sel_|class_|method_)')
stub cxx /usr/lib/libc++.1.dylib $(pick '^_Z')
ld "${LF[@]}" -bundle -undefined dynamic_lookup -dead_strip -o $B/Mali400GLDriverEX "${OBJ[@]}" "${LIB[@]}" \
  $STUB/{System,IOKit,IOSurface,CoreFoundation,objc,cxx}.dylib
cp $B/Mali400GLDriverEX $OUT/bundle.unstripped    # to look up addresses from j3gltest's log
strip -x $B/Mali400GLDriverEX
python3 tools/codesign.py $B/Mali400GLDriverEX --ident com.exy.Mali400GLDriverEX > $OUT/bundle.cdhash
cp $D/Info.plist $B/Info.plist
cat $OUT/*.cdhash; ls -l $OUT/j3gltest $B/Mali400GLDriverEX
