#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later

# Standalone Android/Termux smoke test. Does not launch iOS or change app data.
# Copy gpu-host, libreims_vgpu.so, reims-vgpu-compile and harness into DIR.
# Usage: turnip-probe.sh DIR [ICD_JSON]
set -eu
D=$(cd "${1:?directory with Android binaries}" && pwd)
ICD=${2:-${PREFIX:?Termux PREFIX}/share/vulkan/icd.d/freedreno_icd.aarch64.json}
test -r "$ICD"
for f in gpu-host libreims_vgpu.so reims-vgpu-compile harness; do
    test -r "$D/$f"
done
test -x "$D/gpu-host"
test -x "$D/harness"
R=$(mktemp -d "$D/probe.XXXXXX")
mkdir "$R/tmp"
export HOME="$R" TMPDIR="$R/tmp"
export LD_LIBRARY_PATH="$D:${PREFIX}/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export VK_DRIVER_FILES="$ICD"
socket="@idroid-turnip-probe-$$"
echo "Logs: $R"
# Strict control: never accept a driver that lacks required calibrated timestamps.
status=0
M2V_ALLOW_UNCALIBRATED_GPU=0 timeout 8 "$D/gpu-host" -v "$socket-strict" > "$R/strict.log" 2>&1 || status=$?
if grep -q 'listening on' "$R/strict.log"; then
    echo "Strict mode already starts; the driver does not need the compatibility mode."
elif [ "$status" -eq 1 ] && grep -q 'VK_EXT_calibrated_timestamps' "$R/strict.log"; then
    echo "Strict mode refused missing calibration as expected."
else
    cat "$R/strict.log"
    exit 1
fi
status=0
M2V_ALLOW_UNCALIBRATED_GPU=1 timeout 8 "$D/gpu-host" -v "$socket-compat" > "$R/compat.log" 2>&1 || status=$?
# A working host is intentionally terminated by timeout, never a successful early exit.
[ "$status" -eq 124 ] && grep -q 'listening on' "$R/compat.log" || {
    cat "$R/compat.log"
    exit 1
}
grep -E 'wire |surfaces:|listening on' "$R/compat.log"
M2V_ALLOW_UNCALIBRATED_GPU=1 timeout 60 "$D/harness" > "$R/harness.log" 2>&1 || {
    cat "$R/harness.log"
    exit 1
}
grep -q 'harness: ok' "$R/harness.log"
echo "GPU host and C API smoke tests passed."
