#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compare two explicitly selected Vulkan ICDs under active validation.
# The caller stages trusted drivers/layers and their dependency closure.
set -eu
[ "$#" -ge 5 ] && [ "$#" -le 6 ] || {
  echo "usage: $0 PROBE SPIRV OLD_ICD NEW_ICD LOG_DIR [REPETITIONS]" >&2
  exit 2
}
probe=$1
spirv=$2
old=$3
new=$4
logs=$5
n=${6:-8}
case "$n" in ''|*[!0-9]*) exit 2;; esac
[ "$n" -ge 1 ] && [ "$n" -le 1000 ] || exit 2
[ -r "$old" ] && [ -r "$new" ] || exit 2
: "${VK_LAYER_PATH:?Stage the Khronos validation layer and set VK_LAYER_PATH}"
mkdir -p "$logs"
export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
export VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true
unset TU_DEBUG
old_ok=0; new_ok=0
i=1
while [ "$i" -le "$n" ]; do
  if [ $((i % 2)) -eq 1 ]; then order="old new"; else order="new old"; fi
  for version in $order; do
    if [ "$version" = old ]; then icd=$old; else icd=$new; fi
    log="$logs/$version-$i.log"
    VK_DRIVER_FILES="$icd" "$probe" "$spirv" --runtime-clear >"$log" 2>&1 && rc=0 || rc=$?
    if [ "$rc" -eq 0 ] &&
       grep -qx 'Validation tool: active' "$log" &&
       grep -qx 'Split storage runtime-clear: 64 configurations, 32768 pixels, 0 mismatches' "$log" &&
       ! grep -Eq 'VUID-|SYNC-HAZARD|Validation Error' "$log"; then
      if [ "$version" = old ]; then old_ok=$((old_ok+1)); else new_ok=$((new_ok+1)); fi
    else
      printf '%s run %s exit %s (failed or skipped)\n' "$version" "$i" "$rc"
      cat "$log"
    fi
  done
  i=$((i+1))
done
printf 'old passed: %s/%s\nnew passed: %s/%s\n' "$old_ok" "$n" "$new_ok" "$n"
[ "$old_ok" -eq "$n" ] && [ "$new_ok" -eq "$n" ]
