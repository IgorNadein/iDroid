# Samsung Galaxy S23 Ultra compatibility

Status: experimental. GPU host, application sandbox and guest Metal clear/readback verified; full iOS UI boot and stability are not yet verified.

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
Host startup and real pixel readback have now passed; broader draw, compute,
completion and timing semantics remain to be tested. An app-local Turnip loader is now integrated, tested independently of Termux (see below).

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


## Application-local driver

The optional driver is supplied at build time, not downloaded or loaded from
Termux at run time. The staged libraries use private names and the executable
loads the generic Vulkan loader by absolute path in the APK native library
directory. The app writes its ICD manifest under its own files directory.
System Vulkan is tried first. If it refuses, the optional Turnip driver is
tried with the uncalibrated mode; if both refuse, boot uses CPU rendering.
The two backends have separate caches and logs. A file named no-turnip under
files disables the experimental driver; no-gpu still disables GPU boot.

Local build (trusted ARM64 Android/Bionic driver and loader dependency closure,
including libvulkan.so.1 and libvulkan_freedreno.so):

    python3 scripts/stage-turnip.py /path/to/driver-libs build/turnip
    IDROID_TURNIP_LIBS="$PWD/build/turnip" scripts/build-apk.sh

This requires patchelf and readelf. The test driver was Mesa Turnip 26.0.6
from the phone's Termux installation (21 libraries); it is not redistributed
in this repository. A production driver build and its license notices/source
obligations need to be handled before distribution.

A separately signed debug probe APK, dev.idroid.gpuprobe, was installed on the
S23 Ultra. A real Android Activity using Gpu.probe returned YES after the
system-driver refusal; adding no-turnip returned REFUSED. The native C API
harness also passed under the probe APK UID, with no Termux library access.

## Guest rendering proof

tests/guest/metalclear.c creates a Metal texture, clears it to magenta via a
render pass, waits for completion and reads 16 RGBA pixels back. It can be
built with the upstream Xcode test build or, on Linux, using the small
explicit-ABI test builder:

    ANDROID_NDK=/path/to/ndk scripts/build-metalclear-linux.sh

The Linux-built executable was run on the original prepared firmware under
the app UID, in an isolated ikernel process with a separate scratch directory
and GPU host/socket. Results on the actual SM-S918B (twice):

    Metal device: Turnip Adreno (TM) 740
    Metal clear readback: 16/16 correct; first RGBA=255,0,255,255
    exit 0

This proves the guest Metal command and readback path, not the full SpringBoard
display, shader compilation, performance or guest daemon stability. The
existing installation was not replaced; the temporary guest executable was
removed from its root after the test. The developer binaries and logs remain
under files/dev/s23-gpu-test.

## Installed APK: Android display path

The full APK was built on Kali with NDK r29 and a persistent local signing
key. The original guest data was archived (sparse disk preserved), verified,
and restored after changing the APK signature; no firmware download was needed.

The first GPU boot reached SpringBoard, but the display was black. The generic
Turnip ICD does not provide the Android WSI swapchain required by the direct
AHardwareBuffer display path. The GPU host falsely accepted presentation even
though its window remained empty. Disable direct display for the optional
Turnip backend and use the existing ikernel panel-link readback of IOSurfaces;
leave the system Vulkan display path unchanged. An in-place signed APK update
preserved the restored root. SpringBoard wrote home-ready and an Android
screenshot contained the actual home screen. Significant color/texture
corruption and the pre-existing IconServices crash remain; this is not a
production-ready graphical backend. Readback also adds CPU/copy overhead.

## IconServices: shared mapping corruption fixed

The CPU-only control had correct UI geometry but placeholder icons. A targeted
iconservicesagent syscall/VM trace showed the index file mapped MAP_SHARED,
followed by a large vm_copy snapshot replacing that mapping with private CoW
memory. This lost file writes and broke aliases. Restrict the snapshot fast
paths to private writable destination mappings; shared and mixed destinations
use a real copy into the existing mapping.

The guest regression tests/guest/vmcopyshared.c ran on SM-S918B against both
kernels: old returned 1 (file, aliases and subsequent writes all failed); new
returned 0 (all passed, private snapshots still isolated). After installing
the updated APK, moving only the regenerable IconsCache to a backup directory,
and restarting CPU mode, real application icons appeared, with zero observed
IconServices faults during the initial boot. GPU color corruption, wallpaper
and widget rendering still need independent validation.

## XR10 panel readback colour fix

After the shared-memory fix, IconServices stayed alive on Turnip but colour
bands remained even in Settings. Scanout instrumentation confirmed that the
GPU compositor presents a two-plane 'b3a8' IOSurface (1170x2532, colour row
4736 bytes), whereas hostlink always interpreted its words as BGRA8.
Decode plane 0 as BGR10 XR (blue bits 0-9, green 10-19, red 20-29; nominal
SDR codes 384..894), use the plane's own offset and stride, and clamp to
opaque RGBA8 for the existing panel protocol. Keep the BGRA8 path unchanged.
The host regression covers every 10-bit code and the packed RGB order.
After building and installing the signed APK in place, a guest panel capture
showed normal wallpaper, icon colours and Dock with the GPU host active.
This is an SDR readback conversion, not full HDR/colour-space management.
Widgets still appear blank and animation speed and stability need further
verification; the unsupported FetchedAttachment draw is not fixed here.

## Control Center: BGR10 XR source-over on a single-dual-source device

Control Center sometimes triggers a backboardd abort ("Metal failed to build
render pipeline"). The on-device refused-pipeline record confirmed that
path_blit_frag_lph writes three outputs: BGR10XR color 0 (premultiplied
source-over), RGBA16Float color 1 (write mask none), R32Float color 2 (red).
The translator synthesized a second output for color 0 to pass its source
alpha; Vulkan's dual-source limit of 1 then rejected the pipeline (3 outputs).
CPU and a trial reduce-transparency setting did not reliably avoid all crashes;
the accessibility preference was restored.

For BGR10XR premultiplied source-over (One, OneMinusSourceAlpha, Add) on
profiles with maxFragmentDualSrcAttachments <= 1, use the spare alpha lane
of the first output and ordinary SRC_ALPHA factors instead. Keep the existing
XR correction of the RGB source term. The alpha blend preserves opaque
padding where the target starts opaque (a + 1*(1-a)); arbitrary initial
padding bits are not guaranteed to become ones. The format has no observable
Metal alpha, but raw padding-bit readback can differ; this is experimental.
No Vulkan capability or limit is inflated, and BGRA10XR, other blends and
high-limit devices retain their original path.

Four extended_blend unit tests passed, including the new low-limit test.
A synthetic two-output pipeline using stage_io.ll compiled successfully
with LLVM 22 on a profile limited to one dual-source attachment: its
SPIR-V contains no index-1 output, and its blend uses native source alpha.
LLVM 19 could not assemble the modern AIR fixture; LLVM 22 was used instead.
No Apple metallib or captured diagnostic records are included in Git.
The new Android GPU build and full on-device Control Center regression
remain to be verified.

### Shader cache migration and remaining Control Center gap

The first signed update with the BGR10XR blend change reused compiled
artifacts from the previous translator and repeatedly failed with
NeedsInput(ColorWrites), aborting backboardd. Rolling back restored boot.
Reinstalling exactly the same new APK with the host's .cache moved aside
restored home-ready without that error. The old cache is retained locally.
Bump the translator SEMANTICS_VERSION from 2423 to 2424 so future updates
reject stale artifacts by key and envelope, not by manual cache removal.
The explicit old-envelope regression and the multiple-output compile test
passed on Kali with LLVM 22.

The Control Center regression did not pass end-to-end. A separate refusal
was captured for fixed_frag_lph_cpf: RGB10A82PXR10 with source RGB/alpha
OneMinusDestinationAlpha, destination RGB/alpha One, Add. The existing
two-plane blend implementation cannot read destination alpha from the other
plane for the RGB equation. This is not the previous dual-source limitation
and must not be bypassed by substituting opaque destination alpha. The
new build remains experimental; a fresh-cache home-ready marker does not
prove compositor stability. The automated test also encountered an unrelated
MobileInstallationHelperService credential-restoration abort; distinguish
that process from backboardd when assessing the UI. No guest shader binary
or captured descriptor record is published.

### Local Turnip 26.3.2 candidate

The newer candidate is staged independently in build/turnip-26.3.2
(21 private libraries, generic loader 1.4.352). Audit an existing
package without patchelf:

    python3 scripts/stage-turnip.py --verify build/turnip-26.3.2

The build script performs this check before replacing the previous
APK output. Both private packages passed the ELF closure audit.
The new candidate passes explicit-loader surface tests and existing
host/C harness smoke under Termux, but an intermittent RGB transfer
defect is reproduced even without runtime/guest code. It is not yet
qualified for app deployment; see the stability roadmap. Driver
sources/notices must be handled before redistribution.
