#!/bin/bash
# Compile Mesa's lima driver for iOS 9 (armv7).  Needs meson, ninja and bison 3 in PATH.
# Once before: Mesa 2860cb498672a6cf5c36202039f9cc3eeed26849 in out/mesa-lima with mesa-lima-ios.patch applied,
# toolchain/*.in copied to out/ios-gl (ios9-armv7.cross, pkgconfig/libdrm.pc) with @ROOT@ filled in, and
#   meson setup out/mesa-ios9 out/mesa-lima --cross-file out/ios-gl/ios9-armv7.cross --buildtype release \
#     -Dplatforms= -Dgallium-drivers=lima -Dvulkan-drivers= -Dglx=disabled -Degl=disabled -Dgles1=enabled \
#     -Dgles2=enabled -Dllvm=disabled -Dshader-cache=disabled -Dlibunwind=disabled
set -euo pipefail
cd "$(dirname "$0")/../.."
meson configure out/mesa-ios9 -Dshader-cache=disabled -Dlibunwind=disabled \
  -Dcpp_args='-fno-stack-protector -fno-exceptions'
exec nice ninja -k 0 -j "${JOBS:-3}" -C out/mesa-ios9 \
  src/gallium/drivers/lima/liblima.a src/panfrost/shared/libpanfrost_shared.a \
  src/gallium/auxiliary/libgallium.a src/mesa/libmesa.a src/mesa/glapi/shared-glapi/libglapi.a \
  src/compiler/glsl/libglsl.a src/compiler/glsl/glcpp/libglcpp.a src/compiler/spirv/libvtn.a \
  src/compiler/nir/libnir.a src/compiler/libcompiler.a src/util/libmesa_util.a \
  src/util/blake3/libblake3.a src/c11/impl/libmesa_util_c11.a
