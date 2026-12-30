#!/bin/bash
# Makes build/boot/ftlc, the first compiler that strict/build.sh needs, with GCC in a container.
# Run once after cloning; it takes some minutes, and strict/build.sh takes seconds after that.
# Usage: strict/bootstrap.sh
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
# Every script here runs the compiler in an image of this name. Any image with GCC 15 and bash will do.
podman image exists ftlc-llvm || { podman pull docker.io/library/gcc:15 && podman tag docker.io/library/gcc:15 ftlc-llvm; }
exec podman run --rm --network none -v "$top:/w" -w /w ftlc-llvm bash -c '
set -eu
[ "$(uname -m)" = aarch64 ] || { echo "these scripts build for arm64 Linux only; on another machine follow docs/build.md"; exit 1; }
D="-DFTL_ARCH_A64 -DFTL_OS_LINUX -fsigned-char"; G=build/boot/gen; mkdir -p $G
g++ -std=c++23 -O1 -w $D src/tools/mkembed.cpp -o build/boot/mkembed && build/boot/mkembed src $G a64-linux
g++ -std=c++23 -O1 -w $D -Isrc -I$G src/tools/mkimage.cpp -o build/boot/mkimage
build/boot/mkimage $G/libimage.bin $G/libimage_embed.cpp
g++ -std=c++23 -O0 -w $D -Isrc -I$G src/unity.cpp -static -o build/boot/ftlc
build/boot/ftlc --version | head -1
'
