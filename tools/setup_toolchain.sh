#!/usr/bin/env bash
# Download the Arm GNU Toolchain (arm-none-eabi) into .toolchain/ and print
# the CROSS prefix to pass to make.
set -euo pipefail

URL="https://developer.arm.com/-/media/Files/downloads/gnu/13.2.rel1/binrel/arm-gnu-toolchain-13.2.rel1-darwin-x86_64-arm-none-eabi.tar.xz"
DIR="${1:-$(cd "$(dirname "$0")/.." && pwd)/.toolchain}"
NAME="arm-gnu-toolchain-13.2.Rel1-darwin-x86_64-arm-none-eabi"

mkdir -p "$DIR"
if [ ! -x "$DIR/$NAME/bin/arm-none-eabi-gcc" ]; then
    echo "Downloading Arm GNU Toolchain into $DIR ..." >&2
    curl -fL "$URL" | tar -xJ -C "$DIR"
fi
echo "$DIR/$NAME/bin/arm-none-eabi-"
