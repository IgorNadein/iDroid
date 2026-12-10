#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Run paired baseline/noubwc experiments without changing any installed app or driver settings.
# Requires a staged test binary and AIR fixtures; Vulkan/LLVM environment is provided by caller.
set -eu
[ "$#" -ge 2 ] && [ "$#" -le 3 ] || {
  echo "usage: $0 RUNTIME_TEST LOG_DIR [REPETITIONS]" >&2
  exit 2
}
test_bin=$1
log_dir=$2
repetitions=${3:-24}
case "$repetitions" in ''|*[!0-9]*) exit 2;; esac
[ "$repetitions" -ge 1 ] && [ "$repetitions" -le 1000 ] || exit 2
mkdir -p "$log_dir"
baseline_shader=0; baseline_clear=0; noubwc_shader=0; noubwc_clear=0
i=1
while [ "$i" -le "$repetitions" ]; do
  # Alternate order, so time and warmup are not confounded with the driver flag.
  if [ $((i % 2)) -eq 1 ]; then modes="baseline noubwc"; else modes="noubwc baseline"; fi
  for mode in $modes; do
    for kind in shader clear; do
      if [ "$kind" = shader ]; then
        filter=translated_split_storage_gpu_readback
        expected='translated split storage: 8 cases'
      else
        filter=split_storage_clear_only_gpu_readback
        expected='clear-only split storage: 8 cases'
      fi
      log="$log_dir/$mode-$kind-$i.log"
      if [ "$mode" = baseline ]; then
        (unset TU_DEBUG; "$test_bin" "$filter" --nocapture --test-threads=1) >"$log" 2>&1 && rc=0 || rc=$?
      else
        TU_DEBUG=noubwc "$test_bin" "$filter" --nocapture --test-threads=1 >"$log" 2>&1 && rc=0 || rc=$?
      fi
      if [ "$rc" -eq 0 ] && grep -q "$expected" "$log"; then
        case "$mode-$kind" in
          baseline-shader) baseline_shader=$((baseline_shader+1));;
          baseline-clear) baseline_clear=$((baseline_clear+1));;
          noubwc-shader) noubwc_shader=$((noubwc_shader+1));;
          noubwc-clear) noubwc_clear=$((noubwc_clear+1));;
        esac
      else
        printf '%s %s run %s exit %s (failed or skipped)\n' "$mode" "$kind" "$i" "$rc"
        grep -A7 'panicked at' "$log" || true
      fi
    done
  done
  i=$((i+1))
done
printf 'baseline shader: %s/%s\nbaseline clear: %s/%s\nnoubwc shader: %s/%s\nnoubwc clear: %s/%s\n' \
  "$baseline_shader" "$repetitions" "$baseline_clear" "$repetitions" "$noubwc_shader" "$repetitions" "$noubwc_clear" "$repetitions"
[ "$baseline_shader" -eq "$repetitions" ] && [ "$baseline_clear" -eq "$repetitions" ] &&
  [ "$noubwc_shader" -eq "$repetitions" ] && [ "$noubwc_clear" -eq "$repetitions" ]
