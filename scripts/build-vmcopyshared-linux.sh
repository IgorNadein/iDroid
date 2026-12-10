#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

set -eu
cd "$(dirname "$0")/.."
NDK=${ANDROID_NDK:?set ANDROID_NDK}
BIN=$(echo "$NDK"/toolchains/llvm/prebuilt/*/bin)
D=build/guest-vmcopyshared
mkdir -p "$D" build/guest
cat > "$D/libSystem.tbd" <<'TBD'
--- !tapi-tbd-v3
archs: [ arm64 ]
platform: ios
install-name: /usr/lib/libSystem.B.dylib
exports:
  - archs: [ arm64 ]
    symbols: [ _mach_task_self_, _mach_vm_copy, _mmap, _munmap, _mkstemp, _ftruncate, _pread, _close, _unlink, _printf, _memset, dyld_stub_binder ]
...
TBD
"${CLANG:-clang}" -target arm64-apple-ios17.0 -O1 -fno-stack-protector -fno-builtin -c tests/guest/vmcopyshared.c -o "$D/test.o"
"$BIN/ld64.lld" -arch arm64 -platform_version ios 17.0 27.0 -adhoc_codesign -o build/guest/vmcopyshared "$D/test.o" "$D/libSystem.tbd" -e _main
