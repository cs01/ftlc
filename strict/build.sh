#!/bin/bash
# Builds build/ftlc (arm64 Linux) from this tree inside a container, with the
# last compiler built here, or with build/boot/ftlc the first time.
# Usage: strict/build.sh            (from the repo's top directory, on the Mac)
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
exec podman run --rm --network none -v "$top:/w" -w /w ftlc-llvm bash -c '
set -eu
old=build/boot/ftlc; [ -x build/ftlc ] && cp build/ftlc build/prev && old=build/prev
flags="-std=c++23 -O1 -Wall -Wextra -Wno-unused-parameter"
D="-DFTL_ARCH_A64 -DFTL_OS_LINUX -fsigned-char"; G=build/gen/a64-linux; mkdir -p $G
if [ ! -f $G/libimage_embed.cpp ] || [ -n "$(find src/rt src/tools -newer $G/libimage_embed.cpp -type f | head -1)" ]; then
  $old -std=c++23 -O1 $D src/tools/mkembed.cpp -o build/mkembed && build/mkembed src $G a64-linux
  $old -std=c++23 -O1 $D -Isrc -I$G src/tools/mkimage.cpp -o build/mkimage
  build/mkimage $G/libimage.bin $G/libimage_embed.cpp
fi
$old $flags $D -Isrc -I$G src/unity.cpp -static -o build/ftlc.new
mv build/ftlc.new build/ftlc
build/ftlc --version | head -1
'
