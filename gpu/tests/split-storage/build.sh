#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
OUT=${OUT:-"$HERE/../../../build/s23-test/split-storage"}
mkdir -p "$OUT"
case "${1:-all}" in
  all|native)
    : "${ANDROID_NDK:?Set ANDROID_NDK to the Android NDK directory}"
    CXX=$(echo "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/aarch64-linux-android33-clang++)
    "$CXX" -std=c++20 -O2 -Wall -Wextra -Werror -static-libstdc++ \
      "$HERE/probe.cpp" -lvulkan -o "$OUT/probe"
    ;;
esac
case "${1:-all}" in
  all|shaders)
    glslangValidator -V --target-env vulkan1.3 "$HERE/write.comp" -o "$OUT/write.comp.spv"
    ;;
  native) ;;
  *) echo "usage: $0 [all|native|shaders]" >&2; exit 2 ;;
esac
