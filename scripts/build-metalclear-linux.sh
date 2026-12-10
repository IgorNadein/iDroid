#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Build the small guest Metal clear/readback test without an Apple SDK.
# It uses a minimal explicit ABI and links only against the guest's own libraries.
# Full iOS bundles and shader fixtures still require Xcode.
set -eu
cd "$(dirname "$0")/.."
NDK=${ANDROID_NDK:?set ANDROID_NDK}
BIN=$(echo "$NDK"/toolchains/llvm/prebuilt/*/bin)
D=build/guest-metalclear
mkdir -p "$D" build/guest
python3 - "$D" <<'PY'
import sys
from pathlib import Path
root = Path(sys.argv[1])
for name, install, symbols in [
    ('libSystem', '/usr/lib/libSystem.B.dylib', ['_puts', '_printf', 'dyld_stub_binder']),
    ('libobjc', '/usr/lib/libobjc.A.dylib', ['_objc_getClass', '_sel_registerName',
      '_objc_msgSend', '_objc_autoreleasePoolPush', '_objc_autoreleasePoolPop']),
    ('Metal', '/System/Library/Frameworks/Metal.framework/Metal', ['_MTLCreateSystemDefaultDevice']),
]:
    (root / (name + '.tbd')).write_text(
        '--- !tapi-tbd-v3\narchs: [ arm64 ]\nplatform: ios\ninstall-name: ' + install
        + '\nexports:\n  - archs: [ arm64 ]\n    symbols: [ ' + ', '.join(symbols) + ' ]\n...\n')
PY
"${CLANG:-clang}" -target arm64-apple-ios17.0 -O1 -fno-stack-protector -fno-builtin \
  -c tests/guest/metalclear.c -o "$D/metalclear.o"
"$BIN/ld64.lld" -arch arm64 -platform_version ios 17.0 27.0 -adhoc_codesign \
  -o build/guest/metalclear "$D/metalclear.o" "$D/libSystem.tbd" "$D/libobjc.tbd" "$D/Metal.tbd" -e _main
echo 'Built build/guest/metalclear'
