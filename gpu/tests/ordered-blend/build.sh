#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds owned shaders and the independent Android probe. Can be split across
# Kali (NDK) and Termux (glslangValidator); no SDK, firmware or guest files read.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
OUT=${OUT:-"$HERE/../../../build/s23-test/ordered-blend"}
mkdir -p "$OUT"
case "${1:-all}" in
  all|native)
    : "${ANDROID_NDK:?Set ANDROID_NDK to the Android NDK directory}"
    CXX=$(echo "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/aarch64-linux-android33-clang++)
    "$CXX" -std=c++20 -O2 -Wall -Wextra -Werror -static-libstdc++ \
      "$HERE/probe.cpp" -lvulkan -o "$OUT/ordered-blend-probe"
    ;;
esac
case "${1:-all}" in
  all|shaders)
    glslangValidator -V --target-env vulkan1.2 "$HERE/ordered.vert" -o "$OUT/ordered.vert.spv"
    glslangValidator -V --target-env vulkan1.2 "$HERE/ordered.frag" -o "$OUT/ordered.frag.spv"
    ;;
  native) ;;
  *) echo "usage: $0 [all|native|shaders]" >&2; exit 2 ;;
esac
