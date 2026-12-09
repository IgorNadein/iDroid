# Samsung Galaxy S23 Ultra compatibility

Status: experimental, not ready for deployment.

Baseline measured on SM-S918B (Android 17/API 37, Linux 5.15.197, Adreno 740).
The installed Android package is dev.idroid.panel 0.1. No device settings,
firmware or application data have been changed.

## Reproduced GPU initialization failure

| Required capability | Qualcomm Vulkan | Mesa Turnip 26.0.6 |
| --- | --- | --- |
| shaderInt64 | no | yes |
| shaderTessellationAndGeometryPointSize | no | yes |
| shaderOutputLayer | no | yes |
| shaderOutputViewportIndex | no | yes |
| VK_EXT_calibrated_timestamps + both required time domains | no | no |

The original GPU host was run separately with the already-installed Termux
Turnip ICD. It selected the Adreno 740 and reported only the calibrated
timestamps extension and two time domains as missing. This is a standalone
diagnostic, not an app-sandbox integration test.

The metal2vulkan patch adds an experimental Android-only opt-in,
M2V_ALLOW_UNCALIBRATED_GPU=1. The extension is not enabled or called if it or
the required time domains are missing; calibrated absolute GPU times remain
unavailable. All other feature and limit checks remain unchanged. The strict
mode remains the default. The patch also adds a regression test for these rules.

Do not remove the other GPU floor requirements or fake Vulkan feature bits.
Before app integration, verify the host starts with the patched library,
render/read back real pixels with the GPU tests, and validate completion and
timing semantics. A rootless, app-local Turnip loader must be integrated and
tested separately; the app cannot read Termux's private library directory.

## Guest stability

The guest iconservicesagent repeatedly faults with SIGSEGV at PC 0x1c204d824.
The log also reports index update/rename failures. The unslid shared-cache image at the fault PC is IconServices.framework.
The instruction is a 64-bit load from x20 + x8 * 8 after a hash modulo
operation, suggesting an invalid index-table extent or metadata. Root cause
is not yet established; do not disable the core daemon to hide the failure. Android
process exit history did not report an ANR or crash in the last four entries.

## Build and tests

The upstream ikernel built successfully on Kali x86_64 using CMake 3.22.1,
Ninja and Android NDK r27b (27.1.12297006), 29/29 build steps.
The isolated upstream host locktest ran on the S23 Ultra through ADB:
1,600,000 of 1,600,000 increments, no lockers entered while the owner lived,
and all 3 lockers recovered after owner death.

Rust nightly-2026-11-03 and its aarch64-linux-android target are installed on
Kali. All 41 GPU runtime floor tests passed (including the new compatibility
regression test). The Android GPU host and shader helper also build successfully using NDK r27b.
The full rebuilt host starts on Turnip on the phone with the opt-in flag;
strict mode still refuses calibration. Shared surface RAM was reported as
"in place, cached" with 1024 MiB. The upstream C API harness initially failed
because /tmp does not exist on Android. After a TMPDIR-aware fix and descriptor
cleanup, the harness reports "harness: ok" (exit 0). This verifies host and C API
initialization, not guest rendering or application integration.
Use gpu/tests/turnip-probe.sh to reproduce the standalone checks. Do not tag a release based
on this baseline.

Upstream iDroid does not currently declare a repository-wide license.
The modified GPU dependency metal2vulkan is dual-licensed under GPL-2.0-or-later
or LGPL-3.0-or-later. No firmware, binaries or private device logs are committed.
