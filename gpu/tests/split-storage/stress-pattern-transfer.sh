#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Shader-free, paired image transfer diagnostics with exact changing colors.
# Select a single trusted ICD via VK_DRIVER_FILES and stage validation.
set -eu
[ "$#" -ge 2 ] && [ "$#" -le 3 ] || {
    echo "usage: $0 PROBE LOG_DIR [REPETITIONS]" >&2
    exit 2
}
probe=$1
logs=$2
n=${3:-6}
case "$n" in ''|*[!0-9]*) exit 2;; esac
[ "$n" -ge 1 ] && [ "$n" -le 1000 ] || exit 2
: "${VK_DRIVER_FILES:?Select the trusted ICD manifest}"
: "${VK_LAYER_PATH:?Stage the validation layer}"
mkdir -p "$logs"
export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
export VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true
unset TU_DEBUG
modes="pair single upload separate upload-single upload-linear upload-dual-read upload-uncompressed-rgb"
fail=0
skip=0
i=1
while [ "$i" -le "$n" ]; do
    for mode in $modes; do
        log="$logs/$mode-$i.log"
        # No SPIR-V file is needed in any of these modes.
        "$probe" unused.spv "--runtime-clear-pattern-$mode" >"$log" 2>&1 && rc=0 || rc=$?
        if grep -qx 'Validation tool: active' "$log" &&
           ! grep -Eq 'VUID-|SYNC-HAZARD|Validation Error' "$log"; then
            if [ "$rc" -eq 0 ] &&
               grep -qx "Split storage runtime-clear-pattern-$mode: 64 configurations, 32768 pixels, 0 mismatches" "$log" &&
               grep -qx 'Pattern mismatches by plane: RGB=0 alpha=0; poison left RGB=0 alpha=0' "$log" &&
               { [ "$mode" != upload-dual-read ] ||
                 grep -qx 'Dual read buffer mismatches: RGB=0 alpha=0; disagrees with linear RGB=0 alpha=0' "$log"; }; then
                printf '%s %s PASS\n' "$i" "$mode"
                continue
            elif [ "$rc" -eq 77 ]; then
                printf '%s %s SKIP\n' "$i" "$mode"
                skip=$((skip + 1))
                continue
            fi
        fi
        printf '%s %s FAIL (exit %s)\n' "$i" "$mode" "$rc"
        grep -E 'mismatches|VUID-|SYNC-HAZARD|Validation Error' "$log" || true
        fail=$((fail + 1))
    done
    i=$((i + 1))
done
printf 'Failed: %s; skipped: %s; logs: %s\n' "$fail" "$skip" "$logs"
# Skips are not evidence of qualification.
[ "$fail" -eq 0 ] && [ "$skip" -eq 0 ]
