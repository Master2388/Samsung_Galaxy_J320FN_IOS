#!/bin/bash
# Build and ad-hoc sign the iOS 9 SM-J320FN boot helpers.
# Uses Apple clang + ld64 (supports -arch armv7) and stub dylibs so no Apple SDK
# is needed.  The HorizonSetup CDHash is loaded by mkxnu_j3.py --trust-cache.
set -euo pipefail
DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$DIR/../.." && pwd)
LD="${LD:-/usr/bin/ld}"
OUT="$ROOT/out/iosbin"
mkdir -p "$OUT"

CFLAGS=(--target=armv7-apple-ios9.0 -mthumb -Os -Wall -Werror -Wno-incompatible-sysroot -fno-stack-protector)
LDFLAGS=(-arch armv7 -ios_version_min 9.0)

# Stub libSystem so ld64 emits the right LC_LOAD_DYLIB without an Apple SDK.
echo 'void _k(void){}' > "$OUT/kern.c"
clang "${CFLAGS[@]}" -c "$OUT/kern.c" -o "$OUT/kern.o"
"$LD" "${LDFLAGS[@]}" -dylib -install_name /usr/lib/system/libsystem_kernel.dylib -o "$OUT/libsystem_kernel.dylib" "$OUT/kern.o"
cat > "$OUT/libSystem.c" <<'EOF'
void execv(void){} void umask(void){} void sem_open(void){}
void fork(void){} void waitpid(void){} void _exit(void){} void mkdir(void){} void chown(void){} void chmod(void){}
void symlink(void){} void gettimeofday(void){} void settimeofday(void){}
void access(void){} void open(void){} void write(void){} void close(void){} void setsid(void){} void unlink(void){} void dup2(void){}
void usleep(void){} void snprintf(void){} void strlen(void){} void memset(void){} void memcpy(void){}
void mach_absolute_time(void){} int mach_task_self_; int bootstrap_port;
void mach_thread_self(void){} void thread_policy_set(void){} void setpriority(void){} void sync(void){} void reboot(void){}
void bootstrap_look_up(void){} void dlopen(void){} void dlsym(void){}
__asm__(".align 2\n.globl dyld_stub_binder\ndyld_stub_binder:\n bx lr\n");
EOF
clang "${CFLAGS[@]}" -fno-builtin -c "$OUT/libSystem.c" -o "$OUT/libSystem.o"
"$LD" "${LDFLAGS[@]}" -dylib -install_name /usr/lib/libSystem.B.dylib -o "$OUT/libSystem.B.dylib" "$OUT/libSystem.o" "$OUT/libsystem_kernel.dylib"

clang "${CFLAGS[@]}" -c "$DIR/horizon.c" -o "$OUT/horizon.o"
"$LD" "${LDFLAGS[@]}" -execute -pie -o "$OUT/HorizonSetup" "$OUT/horizon.o" "$OUT/libSystem.B.dylib"
python3 "$ROOT/tools/codesign.py" "$OUT/HorizonSetup" --ident com.j3.HorizonSetup > "$OUT/HorizonSetup.cdhash"
echo "HorizonSetup cdhash: $(cat "$OUT/HorizonSetup.cdhash")"
ls -l "$OUT/HorizonSetup"
