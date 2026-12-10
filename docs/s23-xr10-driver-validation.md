# CP2: split XR10 transfer correctness and driver comparison

2026-12-10, SM-S918B / Adreno 740. Follow-up to the
[fork audit](s23-fork-integration-audit.md), starting at 2e8ae1a.
No installed APK or guest data modified. No driver binary or private log
is included in Git.

## Corrected Vulkan usage

The ordinary render alpha plane starts with TRANSFER_DST, not TRANSFER_SRC.
The split-storage candidate copied its alpha image to a host buffer without
TRANSFER_SRC, violating the Vulkan contract. Add TRANSFER_SRC to both
candidate plans, query the actual usage combination independently for
each format, and assert STORAGE | TRANSFER_SRC | TRANSFER_DST in both
the descriptor allocation and AIR readback regressions.
This is necessary irrespective of the driver, but is not the complete
explanation of the intermittent RGB corruption.

Android ARM64 test build passed. With the original driver after this
fix (v5), 10/12 full suites passed; two suites failed (including
no-dispatch and dedicated-image cases). All three descriptor usage
combinations passed. No production storage specialization enabled.

## Diagnostic controls

Readback now logs the actual host memory type, usage flags and number
of mismatching pixels in each plane. A test-only M2V_TEST_SPLIT_MAP_BEFORE
variable chooses mapping before rather than after submitting the GPU work.
Original driver (v6, no layer): map-after 5/12 suites passed, map-before
4/12. Both selected type 0, flags 0x7 (device-local, host-visible and
host-coherent); RGB usage 0x1f, alpha 0xf. Failures had 128, 256, 384,
453, 496 or 512 incorrect RGB pixels and no alpha errors in observed
failing cases. Mapping timing is not a necessary condition.

The independent C++ Vulkan probe now provides --runtime-clear: 64
optimal-image pairs, RGB usage 0x1f (including the implicit resolve
attachment capability), alpha usage 0xf, 31/32 widths, clear to white
and copy back. No compute dispatch, no AIR, no runtime, no pooled memory.
On original Turnip 26.0.6: 2/12 runs passed; with TU_DEBUG=noubwc 12/12.
The test compares each actual pixel; the summary's 32768 positions per
run refers to 64 x 32 x 16 positions (not the sum of both planes).
Rows beyond a short plane's width are not read as initialized data.

Further independent controls on 26.0.6 (no layer):
| Variant | Passed / total |
| --- | ---: |
| Baseline (second batch) | 6/8 |
| RGB without COLOR_ATTACHMENT | 7/8 |
| Direct TRANSFER_DST -> TRANSFER_SRC (no GENERAL transition) | 6/8 |
| Symmetric color-attachment usages | 6/8 |
| Only RGB clear and copy (alpha image allocated but unused) | 8/8 |
| Baseline (third batch) | 12/12 |
| Reverse copy order | 11/12 |
| Extra transfer WAW barrier between copies | 11/12 |
| Alpha buffer offset 64 KiB | 9/12 |

Neither layout GENERAL, the extra attachment usage, copy order, nor
proximity of readback regions is a necessary condition. The single-plane
control is not proof that the second plane alone triggers the defect.
Baseline varies over time, so sequential success counts alone do not
establish a fix. No global UBWC change.

## Validation and newer driver, isolated

Termux signed package indexes supplied:
- mesa-vulkan-icd-freedreno 26.3.2, SHA256
  86ddf3259d529882f41b6da287b395c8e9a11465d40bec7e1930878c70a75cb8
- vulkan-validation-layers 1.4.368, SHA256
  7a1c38cd9b4c83a2a0d944476d5c2a1ac2749fd39705506ec2d260322be42819

Downloaded with apt download, checked hashes against the package
index, extracted with dpkg-deb -x into a separate test directory.
ICD/layer manifest library_path points to the extracted library,
not the installed package. The installed Mesa 26.0.6 and loader are
unchanged. Both drivers enumerate correctly, the runtime's test
guard verifies the active validation tool and fails on layer messages.
Independent probe prints driver identity and active validation state.
New driver supports VK_EXT_image_compression_control and reports
imageCompressionControl=true; the old driver does not advertise it.
No explicit per-image compression change implemented.

With active Khronos validation and synchronization validation requested
via VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true, interleaved old/new
independent Vulkan clear-only runs, no TU_DEBUG:
| Driver | Passed / total | Observed RGB mismatches |
| --- | ---: | --- |
| 26.0.6 | 5/8 | 415, 512, 512 in failing runs |
| 26.3.2 | 8/8 | 0 |

No VUID or synchronization hazard messages observed in those raw logs.
The final probe also passed the ordinary compute test (4 configurations,
2048 positions) on both drivers with active validation. New driver
passed six complete runtime suites (4 tests x 8 scenarios each, 192
scenarios) under the validation layer with no messages and no UBWC
override. All three descriptor usage combinations passed.

Important: the independent reproducer demonstrates corruption without
the Metal runtime or shader execution, and the results strongly implicate
the old driver path. They do not prove a specific Mesa source-code bug,
a specific fixed Mesa commit, or exhaustive reliability of 26.3.2.

## Ordered rendering regression: do not upgrade yet

The existing dynamic_ordered_split_framebuffer_fetch (3 cases, 192
pixels) passed on both versions. However, the existing
dynamic_ordered_split_surface_mixed_draws (64 pixels) failed consistently
on 26.3.2: pixel 0 got ([523, 420, 1023], 235), expected
([421, 936, 1023], 148).

| Driver / setting | Both ordered tests passed |
| --- | ---: |
| 26.0.6 baseline | 3/3 |
| 26.0.6 noubwc | 3/3 |
| 26.3.2 baseline | 0/3 |
| 26.3.2 noubwc | 0/3 |

An additional initial 26.3.2 baseline run also failed the mixed test.
No layer messages observed in these ordered test logs. The new
behavior might arise from a changed device capability or a driver
defect; it must be investigated independently of the transfer issue.
Do not promote the newer driver based on passing storage tests alone.
Keep both ordered framebuffer and mixed IOSurface regressions mandatory.

## Next CP2 gate

Compare enabled extensions/features and selected plans/pipeline forms
between drivers for the mixed surface test, isolate the first incorrect
draw and verify the actual linked SPIR-V and both plane layouts.
Keep the original driver as installed. Consider a targeted
compression-control experiment only where the feature is present;
do not silently disable UBWC or switch the entire renderer.
Then connect the runtime storage binding/specialization and synchronization
with exact readback and ordered rendering gates on the chosen driver.

No app-UID comparison of 26.3.2 this pass: wireless ADB at the previous
endpoint refused connection. No APK updated. The existing calibrated
timestamp opt-in is still required by the runtime tests. No real guest
shader or performance fix is asserted. Logs retained locally under
~/Dev/idroid-test/split-storage/{transfer-src-v5,mapping-v6,raw-asymmetric,
raw-variants,raw-copy-variants,driver-ab,mesa2632-runtime,ordered-driver-ab}.

## Follow-up: mixed rendering regression corrected in the runtime

The earlier final-six-draw test did not expose a latent issue on
26.0.6. A prefix diagnostic checked every prefix of the same ordinary /
ordered / ordered / ordinary / ordered / ordered sequence. Both driver
versions selected local_read=true, ordered_color=true, feedback_loop=true;
both planes were in place, with 256/64-byte pitches and 0/2048 offsets.

Before the fix, prefixes 2, 3 and 5 failed identically on both drivers;
1 and 4 passed on both. Prefix 6 passed on 26.0.6 and failed on 26.3.2.
Pixel 0 after two draws was ([516,316,1023],207) instead of
([412,802,1023],112), consistent with blending over the original clear
rather than the ordinary draw. Thus the earlier distinction is not a
26.3.2-only regression.

The runtime's prepare_local_inputs used to return when no image layout
barrier was needed, even after draws in a rendering instance. Changing
the physical input slot set on GENERAL-home surface images now ends
the rendering, records the existing full command memory dependency
(and any necessary image barriers), and resumes with LOAD. Consecutive
draws with the same input mask remain inside one rendering instance and
use rasterization-order attachment access. No driver identity check,
compression override or numerical tolerance change. The explicit
rendering boundary is a conservative correctness choice for this mode
switch; the precise driver internal reason for the earlier stale read
was not established. The Vulkan specification's automatic ordering
includes preceding fragments, so do not claim that skipping the boundary
was necessarily an application VUID violation.

After the fix the independent prefix invocations passed 6/6 on each
driver. The permanent mixed test now checks all six prefixes by default,
384 pixels per device, and exact rendering-interruption counts
0/1/1/2/3/3. The existing framebuffer-fetch test still checks 192
pixels including multiple fragments per draw. On each driver, five
complete suites of the two tests passed under active validation with
synchronization validation requested; no layer messages. The new
driver also passed all four translated/clear-only storage tests (32
cases), without TU_DEBUG. Tests continue using the uncalibrated
timestamp opt-in.

The mixed-render gate for 26.3.2 is now passed in Termux. App-private
dependency staging, app UID and guest integration tests still pending;
do not claim a production driver upgrade or complete iOS rendering.
Existing installed APK and driver untouched. No production split storage
activation yet. Logs: mixed-prefix-v1-logs, mixed-prefix-v2-logs,
mixed-prefix-v3-logs and mixed-prefix-v3-stress.
