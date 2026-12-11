# S23 Ultra: stability and frame pacing

## Release gates

1. Cold and warm boot: a real panel frame, home-ready and a healthy compositor;
   a marker or a surviving Android process alone is not enough.
2. Repeat gestures, opening/closing Control Center and notification center,
   app switching, Settings, keyboard, sleep/wake. Record actual backboardd and
   SpringBoard faults separately from unrelated background service failures.
   Initial gate: 10 consecutive cycles of each basic scenario and 30 minutes
   of mixed interaction with no compositor restart or frozen display.
3. No new unsupported render pipelines in the covered scenarios. Keep refusal
   records private; use minimal owned reproductions in regression tests.
4. Measure delivered frames, inter-frame gaps, CPU/GPU work, and memory.
   First performance goal: 30 FPS during sustained animation, then 60 FPS
   where the hardware and render path allow it; do not infer FPS from a
   microbenchmark or a short gesture including an idle interval.
5. Update in place, test both fresh and warm shader caches, keep a known-good
   signed APK for rollback. Never clear the guest filesystem.

## Baseline (2026-12-10, SM-S918B, Turnip)

The alpha blend experiment (538fc15) with a fresh cache initially booted,
but later refused destination-over on RGB10A82PXR10 and stopped delivering
panel frames despite continuing GPU calls. Restored APK 7043405 and the
previous shader cache; the experimental cache and logs are retained locally.
The baseline is usable on the home screen, not a fully stable release.

The phone-side tools/s23-panel-probe.py measured four home gestures, including
an approximately 0.8 s settling interval each. 63 delivered frames over
6.005 s total, about 10.49 frames/s; median gaps per gesture 76.55, 80.22,
94.79, 88.95 ms, maximum observed gap 219.25 ms. No new backboardd faults
during this short run. This measures changed frames received over the panel
socket, not all rendered frames or physical display refresh. A second panel
client introduces additional work. A no-frame capture is invalid, not a
meaningful zero-FPS benchmark.

## Graphics compatibility backlog (priority: correctness)

| Class | Observation | Work needed |
| --- | --- | --- |
| Shader cache | ColorWrites regression on update | Versioned artifacts (e9907cc, tested on host; upgrade validation pending) |
| BGR10 XR source-over | Low dual-source limit | Candidate 538fc15, needs full graphics regression |
| TwoPlaneBlend | Destination-over reads destination alpha from separate plane | Ordered read of both planes, correct RGB and alpha equations; owned reference fixtures |
| FetchedAttachment | luma_boost draw refused | Inspect target usage, stand-in and feedback-loop/shadow-copy support; reproduce before extending |
| XR storage | backdrop_capture_compute_tile rejects storage element | Verify view formats, read/write semantics and conversion path |
| Display liveness | No panel frames after compositor restart | Reproduce restart and verify fresh scanout ownership/notification; separate sleeping panel from freeze |
| Background services | MobileInstallationHelperService credential-restoration abort | Audit guest setugid semantics; do not count as a compositor fault |

No fake Vulkan limits or silent skipping of critical draws. A split-plane
blend cannot treat destination alpha as one: it changes the equation.
Validate synthetic regressions and grouped changes before installing
another experimental build.

## Output optimization

XR10 conversion now uses four ARM NEON lanes with a scalar tail and unaligned
row support. Tests compare every 10-bit code in each channel, padding bits,
and varied row lengths against the scalar reference. On S23 Ultra, 40
1170x2532 conversions averaged 2.340 ms scalar vs 1.699 ms vectorized
(1.38x); this excludes hashing, GPU synchronization, socket copies and
Android presentation. Host tests and Android kernel compilation passed.
The panel hashes converted pixels with four independent accumulators;
padding-only changes need not send a frame. End-to-end timing and liveness
with the new kernel are not yet tested.

Next: prioritize missing blend/fetch functionality and scanout recovery,
then profile GPU-host submission waits and per-frame transfers. At this
resolution a raw RGBA frame is approximately 11.85 MB; at 60 FPS the raw
payload alone is approximately 711 MB/s. Avoid unnecessary copies, and
investigate a shared-buffer presentation path before trying to raise the
frame rate cap.

### Scanout liveness hardening

The stalled-session log contains a successful new panel listener and XR10
scanout after backboardd restarted. A port-binding failure alone therefore
does not explain that session. Code audit found independent correctness and
liveness defects:

- GPU CPU-lock timeout previously fell through as success, potentially
  discarding still-running writes and reporting stale pixels. A failed
  download also looked successful. Preserve pending writes/dirty state and
  return the actual IOReturn; guest IOSurfaceLock and panel reads propagate
  the failure. No CPU read is reported ready after unsuccessful sync.
- A panel client consumed the last changed notification even if its read
  failed. Retry the pending scan at 250 ms intervals while the panel is
  powered, without another compositor swap. Do not retry while asleep,
  send duplicate frames, or poll after a successful read.
- A blank swap did not retire the previously shown swap's events. Signal and
  clear those events when the screen lets go of the scanout.
- A listener thread/bind failure left its process permanently marked as
  serving. Reset the start flag so a later swap can attempt to bind again.

Android kernel and GPU-host compilation succeeded. The owned
tests/host/panel_retry.cpp uses the real panel TCP server with a transiently
unavailable one-pixel scanout and a stub host-thread adapter. It passed on
SM-S918B: failure followed by a successful final-frame retry without a new
notification, and pause/recovery through sleep/wake. This is a targeted
transport regression, not proof that the original compositor stall or all
GPU synchronization failures are fixed. Full GPU/guest fault injection and
integration testing are still required. Keep baseline APK installed.

### Ordered blending feasibility on Adreno

The isolated owned GPU fixture in gpu/tests/ordered-blend proves ordered
destination-over on split XR10/R8 optimal images, with no dual-source
blending. Turnip supports VK_EXT_rasterization_order_attachment_access;
32 cases and 8192 pixels matched the quantized CPU reference exactly in
both Termux and the app UID's private Turnip environment. The initial
unquantized shader accumulated up to seven RGB codes of error; explicit
nearest-even code writes fixed that in the fixture. The runtime has not yet
been changed to select this path. Its current sampled framebuffer fetch
does not order overlapping fragments within a draw, and the own-input
render pass path does not currently bind the split alpha plane. Next
integrate the ordered input-attachment path in the runtime and translator,
then run native runtime and actual compositor regressions. The fixture
does not prove Metal half-tile precision or correctness on guest IOSurfaces.

### Ordered input-attachment integration, phase 1

The runtime now queries and enables ordered color attachment access only
when the physical device lists EXT or ARM and reports the color feature.
EXT is preferred when both are listed; depth and stencil ordered-access
features are not enabled. The enabled set passed to the translator matches
the actual device creation chain. The existing render-pass own-input form
sets both the subpass and pipeline rasterization-order flags where supported.
The no-input form and the dynamic-rendering feedback-loop route are unchanged.
Runtime version advanced 2595 -> 2596 for the changed execution behavior.

Host results: 42 floor and 5 feature-enable tests passed. The wider runtime
suite ran 264 tests: 261 passed, 2 intentionally ignored child-process
fixtures, 1 failed source architecture audit (tests::one_path).
All findings are in the previously committed compatibility patch:
Qualcomm fill workaround, opt-in uncalibrated Android GPU mode, and
SPIR-V dump diagnostics. They are technical debt, not waived or hidden.
The audit itself remains unchanged. Android GPU build is tracked separately;
real-device runtime startup and render-pass regressions remain pending.

This is infrastructure for the ordered split-plane implementation, not the
TwoPlaneBlend fix. Adreno reports the feedback loop as well, so its current
dynamic rendering path is deliberately unchanged. Next stage: add an ordered
render-pass variant for passes requiring programmable blends, even on a
feedback-capable GPU; bind the alpha-plane input attachment, carry the
variant through the pipeline key and runtime compatibility checks, and
lower the actual destination-over equation. Do not select it for incompatible
views or layouts, and do not silently permit the refused descriptor.

### Ordered blending integration, phase 2: shader lowering

Phase 1 GPU library/host built successfully for Android. The independent
Turnip host/C API smoke test on S23 Ultra passed (strict calibration
refusal, explicit compatibility mode, host listening, harness OK).
The additional log grep for the extension name returned no match, so
the smoke test does not independently confirm the actual extension
enable list on the device.

Phase 2 lowers the exact split-plane RGB10A82PXR10 destination-over
descriptor through explicitly supplied float input attachments, with
ordered color-access support and a single raster sample. Both RGB and
alpha equations are emitted, with code-space round-even quantization
and zero RGB-plane padding. The link removes fixed-function blending
only for the matching descriptor and both declared input bindings.
No automatic runtime selection yet: the current descriptor mapping
does not advertise the split-plane pair. The existing refusal remains
for all unsupported combinations, including pairs outside the existing
four input slots. The link now permits an empty set 1 placeholder for
shaders that read only input attachments. Semantics version 2424 -> 2425
invalidates previously cached compiled artifacts.

The new owned AIR regression tests a hole in color slots and an alpha
plane at slot 3, refuses missing inputs, checks both declared bindings,
links without fixed blending, and validates SPIR-V. Installed the current
SPIRV-Tools 2026.4 package into an isolated build directory (no system
package changes); the NDK validator is too old for the current tool flags.
Updated the older BGR10 XR source-over regression to expect native alpha
where the actual dual-source limit is one, rather than always expecting
a second output. All seven extended-target tests and four blend unit
tests passed. The new translated shader has not yet been executed on the
phone; the earlier 8192-pixel GLSL probe was a separate feasibility test.
The numerical result approximates Metal's half tile using quantized
per-fragment UNORM storage; no claim of exact Metal equivalence.

Next: connect the two actual plane input references and descriptor views
to a render-pass variant, including feedback-capable devices, and test
the generated shader in that variant on Adreno. Do not select the
programmable shader for a dynamic pass or a bare/no-input variant.
Keep the installed baseline APK unchanged until that integration passes.

### Ordered blending integration, phase 3: generated shader and plane bindings

The generated synthetic AIR->SPIR-V fragment, validated and linked with
set 3 input slots 0 and 1, ran the independent ordered-blend test on the
S23 Ultra under both Termux and app UID/private Turnip. Each of the 32
cases (8192 pixels) matched the quantized reference exactly. The GLSL
control also passed. No guest shader bytes were used or exported.

Prepare actual runtime attachment views for both backends: query optional
input usage alongside the existing feedback usage on ordered-capable GPUs,
including optimal textures, linear buffer-over textures (IOSurface's
separate R8 alpha image included), and exported surfaces. Query the private
alpha image independently. Keep the existing layout for feedback-capable
devices. If combined usage is refused, retain the previous supported
feedback path; never assume that the driver supports a combination from
its individual usage bits. Linear-layout failure also retries without
the additional input flag before dropping feedback.

For the existing render-pass own-input backend, the pipeline compatibility
shape, pass shape, layout selection and descriptor binding now agree on
physical input slots, including appended alpha planes and holes. The
existing four-slot descriptor budget is respected: if the complete pair
set does not fit, keep the color-only form. A view without input usage
or with a stand-in cannot be an own input. Host regression results:
8 render-pass, 8 surface, 42 device-floor tests passed. Runtime cache
version 2596 -> 2597.

Remaining blocker: selecting and compiling the ordered render-pass variant
on a feedback-capable GPU, safely handling ordinary shaders and sampled
feedback reads in the same pass, and preventing a required-input shader
from ever taking a bare/no-input variant. The new plane binding is
wired into the existing render-pass backend, not yet selected for Turnip's
dynamic rendering path. Actual IOSurface rendering and frame rate are not
verified; keep baseline APK installed. Full Android build and runtime
smoke pending. The previously documented source-audit debt remains.

### Ordered blending phase 4: dynamic local read

Turnip on the S23 Ultra reports both rasterization-order attachment
access and dynamic rendering local read. The independent probe now
also runs the actual translated fragment with dynamic rendering,
preserving identity input attachment indices and the GENERAL layout.
Both translated and GLSL control variants passed 32 cases / 8192
pixels each with zero RGB or alpha code error on the phone.

The runtime enables local read only when the device reports the
extension and feature alongside ordered color access and feedback-loop
support. Only the exact supported single-sample split-plane
destination-over blend requests local input slots. Ordinary pipelines
keep their existing path. The encoder validates the selected physical
views, transitions layouts outside rendering, resumes with loads,
binds an immutable descriptor set for the selected views, and restores
layouts when leaving the mode. Repeated draws using the same slots
do not interrupt rendering. Aliased attachment images, known sampled
reads of the same target, GPU-generated commands with local reads,
and a required interruption during visibility counting are refused
rather than recording unsupported work.

Targeted regressions: 43 device-floor, 5 feature-enable and 8
extended-target tests passed. Compiler semantics 2425 -> 2426,
runtime cache 2597 -> 2598. A current Vulkan header package was
extracted into an isolated build directory for the standalone probe;
no system package installation was required.

The standalone dynamic test is not a full runtime IOSurface test.
Mixed ordinary/ordered draws, transitions from sampled feedback,
actual shared-surface bytes, and on-device runtime behavior still
require an integration regression before installing the candidate.
Do not infer compositor stability or FPS from the isolated probe.
The earlier architecture-audit debt and other refused shader
operations remain open. Keep the existing working APK installed.

### Ordered blending phase 5: runtime shared-surface regression

Added a device regression in tests/two_plane_targets.rs, using the owned
color_groups fixture. It creates a shared buffer with separate XR10
color and R8 alpha planes using Buffer::new_ycbcr_texture, with a hole at
color slot 1 and a float reference target at slot 2. The physical inputs
are slots 0 and 3. Six draws in one encoder alternate ordinary and ordered
pipelines; the final two ordered draws are compared against a quantized
reference derived from the float target. All 64 pixels meet the one-code
tolerance and RGB padding is zero. This regression checks the final
sequence after an intervening ordinary write, not each intermediate image.

Cross-compiled the device-test suite under --cfg m2v_gpu for Android
arm64; updated the cfg-gated floor test's feature creation chain for
ordered color and local read. Ran the new test on S23 Ultra both with
Termux Turnip and in the app UID using the app-private Vulkan loader:
1/1 passed in each environment; all resource gauges returned to zero.
The on-device run was explicitly unvalidated (no Khronos validation
layer installed). This is a synthetic IOSurface-like shared-buffer
test, not a test of the actual iOS compositor. Same-image sampled
feedback mixed with ordered reads remains explicitly refused.

For cross-device reproduction, assemble the owned fixture on the build
host with llvm-as-22, copy the bitcode and ARM64 test executable, and
set IDROID_ORDERED_TEST_AIR to the fixture's absolute path. Run
dynamic_ordered_split_surface_mixed_draws --nocapture --test-threads=1
with the intended loader and ICD. The first app-UID invocation had
an incorrect shell-expanded fixture path; the explicit-path rerun
passed. No installed application data or firmware was replaced.

### First installed candidate: 5ebc476 (2026-12-10)

Installed the cumulative candidate with adb install -r, retaining guest
data. Saved the exact previous APK locally and verified its SHA-256
against the known rollback APK. Candidate SHA-256:
5dc8879ebb3e41498e4801e8d78182620c558b035d3ebdb148d5e6fae71f4414.
Fresh home-ready appeared 11 seconds after startup; GPU host listening.
No compositor abort recorded in startup logs.

On SM-S918B, repeated the same four home gestures as the baseline:
86 changed frames in 6.062 s (14.19 delivered FPS versus 10.49 earlier,
roughly +35%); median gaps 65.51, 64.60, 62.09, 70.82 ms; max 88.06 ms
versus 219.25 ms. No compositor faults or panel disconnects. Includes
settle periods and extra panel TCP client; single run, not sustained GPU
FPS or an isolated benchmark of any one change.

Five Control Center open/return cycles plus three additional cycles
selecting the Favorites page all completed, with fresh panel frames and
no logged backboardd abort or breakpoint. Screenshots of the network
and Favorites pages show wallpaper blur, though some icons/effects
are still missing. No new TwoPlaneBlend, DualSourceBlending or
ColorWrites refusal found in these logs. This is a short regression,
not the 30-minute stability gate, and not a clean Vulkan-layer run.

Remaining real guest refusals:
- Draw-FetchedAttachment: luma_boost_lph, requires resolving the
  actual attachment's view/usage/plane requirements. The existing
  sampled fetch path refuses absent shadow/feedback access or a
  separate alpha plane not in feedback layout.
- StorageElement: backdrop_capture_compute_tile_lph, texture slot 1,
  RGB10A82PXR10, case Absent, backing Texture. Split storage writes
  need a genuine representation and ordered synchronization rather
  than pretending that a sampled element is writable.

Keep candidate installed for further testing. Next address these two
classes of missing rendering operations, then extended sleep/wake,
app transitions and mixed interaction, and profile frame transfer.
No guest shader binaries or private screenshots are committed.

### User-reported bugs and Android gesture boundary (2026-12-10)

User's screenshots show localized multicolored corruption in the upper
part of the expanded Information & Reading App Library category, while
the lower icons and backdrop look recognizable. A second screenshot
shows large white widget placeholders and a corrupted strip near the
top. Treat these as separate correctness regressions from the earlier
whole-screen XR10 scanout decoding issue; exact cause not established.
Additional reported issues: native iOS keyboard fails to appear, home/
minimize gestures unreliable, intermittent slowdown. All remain release
blockers; short Control Center regressions do not close them.

Saved private kernel and GPU logs before updating. They still show
FetchedAttachment (luma_boost_lph) and StorageElement (split XR10,
backdrop_capture_compute_tile_lph), plus existing MobileInstallation
helper credential restore abort and other daemon errors. These may
help explain missing content, but a causal link to the keyboard or
widgets has not been demonstrated. No screenshot or guest binary is
committed.

Android's actual mandatory bottom gesture inset on this S23 Ultra is
90 px at 1080x2316, density 450. The full-screen guest previously
extended into this region. PanelGeometry now fits the guest's complete
aspect-preserving rectangle between the mandatory vertical insets,
plus an 8dp touchable rim outside each reserved edge. This intentionally
adds narrow black margins; Android navigation remains available and
the virtual gesture starts above it. Both the raw panel bitmap and GPU
layer use the same rectangle and touch transform. Synthetic back
gestures no longer use a finger slot that ordinary touches may steal;
disconnect resets touch state on the UI thread and invalidates queued
back-completion callbacks. Degenerate layout dimensions are guarded.

Host Java regression: four viewport shapes plus invalid dimensions
passed. APK built and installed in-place (no user data cleared);
fresh home-ready 14 seconds after start. Actual Android screenshot
shows nonblack guest bounds (66,151)-(1014,2203), outside the reserved
bottom strip (starts at 2226). Real Android tap opened guest Settings.
A swipe from the lower touchable strip did not conclusively demonstrate
return home; Android focus subsequently changed to ChatGPT, and the
follow-up direct guest capture timed out with the app backgrounded.
The gesture change is thus a mitigation with working geometry, not
a closed functional bug. No compositor abort recorded in that check.
Candidate retained, previous APK available for rollback.

Next acceptance tests:
- App Library category open/close, widgets page, and raw guest capture
  versus Android panel screenshot at the same state to localize artifact.
- Native iOS keyboard in Settings search and Notes; distinguish a
  missing keyboard window/service from invisible GPU output.
- Verify Android-to-guest home gesture starts at the *virtual* bottom
  edge, repeated from an app and with app switching, not just panel.py.
- Exercise remaining XR fetch/storage paths with original synthetic
  fixtures, then the actual screens; do not hide missing widgets.
- Repeat frame pacing and extended mixed interaction once correctness
  blockers are resolved.

### Input lifetime regression (user video, 2026-12-10)

An 18.7-second user recording of the inset-aware build shows Control
Center closing to Settings, repeated attempts to interact while Settings
remains visible, then the guest lock screen and a return to Settings.
The recording does not establish whether Android intercepted the home
gesture or whether iOS ignored a delivered gesture.

Code audit found an independent definite bug: the panel TCP reader
never released contacts or held keys when its client disconnected.
The global digitizer rejects another DOWN on an already held contact.
Two simultaneous clients also shared wire finger IDs, allowing one
client to interfere with another's contact. The server now maps
connection-local IDs to its five physical slots, serializes input
delivery, and releases only the departing client's held contacts and
keys, at their last coordinates. Invalid/duplicate input is ignored.
No Android system navigation setting is changed.

The real TCP server regression tests/host/panel_input.cpp passed five
consecutive ARM64 runs on SM-S918B, including two clients using the same
wire finger ID, mid-gesture disconnect, held power release, another
client's uninterrupted contact and reconnect. Android kernel build
passed. This addresses stale input state, not proof of correct iOS
Home gesture recognition or the original recording's root cause.
The actual guest gesture and native keyboard still need validation.

### HID collection serialization and queue-pressure handling

The installed 65a5faf build confirmed that ordinary touches open Settings
but a direct panel swipe from y=0.999 still does not go Home, bypassing
Android navigation entirely. Compare the publicly available IOHID event
definitions and WebKit's synthetic touch generator:
- https://github.com/alexandred/VoodooI2C-Rewrite/blob/master/Dependencies/Headers/IOKit/hid/IOHIDEventTypes.h
- https://github.com/WebKit/WebKit/blob/main/Tools/WebKitTestRunner/ios/HIDEventGenerator.mm

Extracted the original digitizer packet builder into kernel/hid_touch.h.
The collection carries the collection option and the DOWN/UP transitions
carry the identity-change bit, while preserving the original edge-tip
flag on the initial child, sender, coordinates, and event wire layout.
The public reference is evidence for the meanings of these fields, not
proof that a generic HID service is sufficient for modern iOS Home
recognition. No synthetic Home action is injected by the gesture path.

hid_enqueue now reports publication success. Commit contact state only
after successful publication; retry a DOWN/UP for up to 30 ms of sleep,
without retrying ordinary moves. Log exhausted transitions and recover a
previous undelivered UP before accepting another wire DOWN. The queue
can still refuse an event; this is bounded mitigation, not guaranteed
delivery. ARM64 packet-builder regression passed on the S23 Ultra,
covering edge origin, identity, multiple contacts, release and invalid
input. Kernel and APK compiled. Full queue-pressure fault injection
and guest parser validation remain pending.

Installed in-place, preserving previous APK for rollback. New APK SHA256:
e32d5dbea37f78ede683d6fb37751a924f05cb549521c40472dce1df58e68036.
Fresh home-ready appeared 10 seconds after start. Ordinary taps still
open Settings. Direct swipes at y=0.999 and y=0.985 both leave Settings
foreground; the latter scrolls content. No backboardd abort or dropped
HID transition was found in the captured kernel log. Search tap did not
produce a confirmed focused field or visible keyboard, so the keyboard
issue remains open. Keep the candidate for testing; do not mark Home
gesture fixed. Next distinguish system gesture routing/registry service
capabilities from digitizer packet fields, using actual guest-side
observations of the events. No private guest screenshots are committed.

### CP2: ordered split-plane framebuffer fetch

Retain the user-reported issues as acceptance tests for the next larger
compatibility update, rather than changing direction on each report.
Continue universal graphics compatibility first, then systematic
correctness/stability/performance checks. Input and keyboard issues
remain open; do not infer their resolution from GPU tests.

Extend the ordered dynamic input-attachment backend beyond destination-over
blending to explicit Metal framebuffer-fetch color inputs for
RGB10A82PXR10. The runtime offers complete physical split pairs within
its existing four-slot budget; only shader operations which actually
read the pair declare input bindings. The compiler selects direct
subpass reads only for single-sample, non-arrayed reads with both
physical slots and the enabled local-read and ordered-access features.
Use the existing XR decode and half-rounded alpha-plane reconstruction.
A mandatory ordered read emits no pushed sampled color/plane word,
so it does not enter the sampled feedback path. The runtime validates
and transitions the actual views through its existing local-read
contract. Unsupported view/usage combinations remain explicit
refusals; the legacy sampled path remains for devices or descriptors
without the required capabilities. Descriptor specialization counts
framebuffer fetch facts rather than only push fields.

Host tests: nine extended-target tests passed, including validation
of the new generated SPIR-V, correct physical indices with a hole,
missing-alpha and missing-feature fallback. Android ARM64 test
executable built. On SM-S918B / Turnip, the new full-runtime
synthetic shared-buffer test passed three cases (one draw, two draws,
two overlapping instances within one draw), 192 pixels checked with
the existing one-code tolerance and zero padding bits. The prior
mixed ordinary/ordered blend test also passed (64 pixels). All
buffer/block/command/event gauges returned to zero after each test.
These are unvalidated device runs (no Vulkan validation layer);
they are not an execution of the actual refused iOS shader. No
claim that the luma_boost_lph failure or any visual bug is resolved.
Compiler semantics 2426 -> 2427, runtime version 2598 -> 2599.
The installed 6278993 APK is unchanged. Current tests built before
the version-only bump; Android GPU release build and full guest
regression remain pending. Next address StorageElement for split
textures with real storage descriptors and encoding, preserving
explicit refusals until both planes and their synchronization work.

### CP2: split-plane storage phase 1 — hardware and descriptor foundation

The guest StorageElement refusal is not solved by treating the existing
sampled view as writable. RGB10A82PXR10 is represented by two images,
A2R10G10B10_UNORM_PACK32 and R8_UNORM. An image write needs a real
storage view with identity components, and a descriptor naming GENERAL.
The color format requires the formatless storage path rather than
the typed Rgb10A2/A2B10G10R10 view.

Added gpu/tests/split-storage, an independent Vulkan compute probe.
On SM-S918B/Turnip, both formats reported STORAGE_IMAGE and
STORAGE_WRITE_WITHOUT_FORMAT and supported combined usage. Optimal
and linear images, each with compute-only and compute+render/input
attachment usage, executed 512 writes apiece. Readback compared packed
RGB words (including padding) and alpha bytes against an independent CPU
reference: 4 configurations, 2048 pixels, zero mismatches. No guest
binaries are used. This is not a Metal encoding conformance test or an
external/shared memory test.

Prepare the optional alpha storage descriptor bank as set 2 binding 1,
65536 descriptors indexed by the existing texture ID. A separate profile
capacity check requires the extra storage-image limits, total resource
and pool budgets, and update-after-bind/formatless support. The existing
sampled-only floor is unchanged. At device creation, the runtime also
queries the combined layout, falling back to sampled-only if unsupported.
Set 2's lazily allocated pool and null initialization account for both
bindings; vacating an index clears the optional storage descriptor too.
The shader and texture-placement paths do not yet populate or consume
this binding. Do not treat capacity as proof of texture storage support.

Host budget regression passed at exact limits and just below each of
four limits, and with the required update-after-bind feature removed.
Android ARM64 test build passed. On S23 Ultra, runtime created the
optional bank and its lazy set/pool lifetime test passed. Both earlier
ordered shared-surface tests passed again (256 pixels total, within
their prior one-code tolerance). Device runs lack Vulkan validation
layers. Runtime cache version 2599 -> 2600 (version-only bump after
these tests).

Remaining: optional per-texture storage image plans for both physical
planes, real identity storage views, index ownership and descriptor
placement/retirement, AIR lowering of XR storage writes and appropriate
guards, and explicit synchronization of both planes for subsequent
sampling/rendering. Test with actual translated kernels, shared and
private memory, usage combinations including feedback, and handle
accesses before lifting StorageElement refusals. The installed APK
is unchanged; accumulate these foundations into the larger CP2 update.

### CP2: split-plane storage phase 2 — resource and linking contracts

The existing SecondPlane image symbol now links sampled images to set 2
binding 0 as before, and the formatless float 2D single-sample,
non-arrayed storage class to binding 1. The linker requires the optional
storage budget and rejects incompatible classes. Compute and graphics
pipeline creation independently refuse a storage-bank layout if the
actual device did not create that optional bank.

The index placement API now accepts a paired alpha storage view
alongside its RGB view, with descriptor updates under the same ownership
lock. A replacement using only sampled alpha clears the previous storage
descriptor, and ordinary vacating clears both. A displaced owner's drop
cannot clear its replacement's descriptors. No production texture
placement supplies an alpha storage view yet.

Added a narrowly scoped candidate optimal-image plan helper for
RGB10A82PXR10 shader-write textures (2D, one level/sample/layer, default
swizzle). It checks both formats' formatless-storage support and each
image's complete usage query, retains existing sampled/render/feedback
usage, and makes both storage views identity-mapped, with GENERAL home.
It deliberately does not enable storage reads. Reuse the existing image
allocation/RAII path, retaining and releasing the second-plane storage
view where made. The helper is exercised by integration tests only,
not normal texture creation: actual AIR lowering and the two-plane
synchronization/feedback-layout contract must be connected first.

Host linker regressions: 52/52, including alpha binding relocation and
refusal for arrayed, multisampled, integer and insufficient-budget
classes. Budget regression 1/1. Android ARM64 test build passed after
using ordinary assertions for ash's non-Debug format/layout types.
On S23 Ultra/Turnip, all three usage combinations (write-only,
read/write usage, read/write/render usage) allocated real RGB and alpha
images and storage views, published both under one index, replaced
the owner with a sampled-only binding, and retired both owners.
Descriptor slots and the reported buffer/block/command/event gauges
returned to zero. This test records no GPU commands, so it checks
allocation/ownership rather than readback of storage descriptors or
the correctness of shader writes. Prior ordered fetch/blend tests
passed (256 pixels in total), as did the optional bank lifetime test.
Device tests still run without the Vulkan validation layer.

Compiler semantics 2427 -> 2428 and runtime version 2600 -> 2601
(version-only bump after tests). No normal StorageElement refusal
removed. Installed APK unchanged. Next: implement the specialized AIR
write variant using the real alpha storage resource, XR encoding and
coordinate guards; execute translated compute writes on the candidate
pair; then integrate actual texture creation and synchronization.
Shared/IOSurface write paths, heap alias transitions and views remain
pending. In particular sampled feedback for a GENERAL-home alpha
image cannot be assumed to have its former feedback layout.

### CP2: split-plane storage phase 3 — explicit AIR write lowering

Added an explicit per-function split_storage_writes slot projection,
separate from the existing raw packed extended_range variants. The
function compile key includes the marked slots. No runtime variant
selection supplies this input yet. The initial lowering accepts only
static write-only float4/half4 2D single-sample, non-arrayed level-zero
writes, with the storage bank and formatless-write capability enabled.
Incompatible storage choices, raw extended-range variants, non-write
texture operations, read_write access and device-coherent writes are
refused. No claim is made for dynamic resource handles or mip views.

The translator declares the formatless float storage image array for
alpha separately from the sampled second-plane array and links it at
set 2 binding 1. Its element is the same resource ID index as RGB.
The existing ExtendedRange::Planes write-code arithmetic performs
NaN cleanup, clamping, scale and rounding. Color codes are converted to
UNORM values over 1023, with zero padding, and alpha code over 255 is
written through the separate storage view. The non-null resource test
precedes the alpha access. A coordinate must fit both image extents
before either store. This is not a two-image atomic write; visibility
and synchronization must be handled by the runtime.

Host tests: two dedicated tests passed, including SPIR-V link and
validation for float and half writes, unchanged ordinary shader
descriptor declarations, insufficient-budget and raw-variant refusal,
and read_write refusal. CPU SPIR-V interpreter checked a 32x32 grid
against ExtendedRange::write_code for finite float inputs, with a
normal pair, an alpha image one column narrower, and a null resource.
No writes outside the pair; no writes to the original target when
the resource is null. The interpreter checks encoded values and
guards, not actual Vulkan format conversion or shader execution
on Adreno. All 52 linker tests and the function-key test passed.
Android ARM64 runtime test executable compiled. Compiler semantics
2428 -> 2429 (version-only bump after tests).

Next execute the actual translated write shader on the device with
real paired views and reference readback, then connect production
texture planning, specialization, binding checks, and synchronization.
Do not lift StorageElement refusals until those are proven.
Shared/IOSurface and feedback layouts remain open. No new APK
installed; the user bug reports remain the next large-update
acceptance tests.

### CP2: split-plane storage phase 4 — translated AIR hardware readback

Added authored float4/half4 AIR fixtures and a test-only runtime integration
test, translated and linked against the actual device profile. It uses the
candidate paired image allocation, real descriptor banks and the runtime
compute pipeline builder. Raw Vulkan command recording is intentional:
normal Metal texture creation and encoder variant selection remain disabled
for this format. Both planes are cleared to a sentinel, transitioned to
GENERAL, dispatched, synchronized to transfer and copied to host memory.
The test compares exact packed RGB words and alpha bytes against
ExtendedRange::Planes.write_code, including zero padding, negative values,
saturation and rounding ties. It dispatches beyond both image extents and
tests equal dimensions, short alpha, short RGB and a null resource ID.
Texture, pipeline and descriptor gauges must return to zero.

Kali Android ARM64 test build passed. On SM-S918B / Turnip Adreno 740:
initial six-case version passed; extended eight-case version observed one
failure on its first invocation (half4, RGB width 31, alpha width 32,
coordinate 4,1: RGB word 0 instead of 2336). The subsequent 13 consecutive
Termux invocations passed all eight cases, each comparing 4064 RGB words
and 4064 alpha bytes. A separate run under run-as dev.idroid.panel, using
the packaged Turnip test driver, passed all eight cases and resource
retirement checks. The first failure remains unexplained; successful
repetitions do not establish deterministic correctness. No comparison
tolerance or automatic retry was introduced to mask it.

The actual device-linked float and half SPIR-V from Termux and app sandbox
were byte-identical and each passed spirv-val --target-env vulkan1.3 on Kali.
Vulkan Validation Layer remains unavailable. Runs use the existing
uncalibrated-GPU mode; without it the runtime refuses the missing
calibrated-timestamp floor. Existing split descriptor ownership regression
passed all three usage combinations, and ordered framebuffer fetch and
mixed ordered/ordinary surface draw regressions passed 192 and 64 pixels
respectively (after staging their existing AIR fixtures).

No production specialization, texture or synchronization path enabled;
no cache version bump is needed for these test-only additions. The
intermittent mismatch is a release gate: investigate its source (including
test synchronization/readback and driver behavior) before runtime
activation. IOSurface, normal encoder synchronization, unsupported
read_write/handle/mip variants, real guest shader scenarios and UI
performance remain unverified. No APK installed or guest data modified.

### CP2: fork audit and readback stability gate

See [s23-fork-integration-audit.md](s23-fork-integration-audit.md) for the
snapshot, commit-by-commit decisions, licensing, integrated kernel fixes and
CP3/CP4/CP5 candidates. Retained our ordered read and split-write implementation.
Integrated edge-origin lifetime, checked IOSurface element-row layout and
Darwin thread identity restore; host and Android ARM64 component tests and
full kernel build passed. Real guest regressions pending; no APK upgrade.

On SM-S918B/Turnip the previous intermittent GPU mismatch is reproducible:
19/24 baseline translated runs passed vs 24/24 with TU_DEBUG=noubwc.
Interleaved batch: 11/12 baseline translated, 12/12 noubwc translated,
12/12 clear-only in each mode. A separate baseline clear-only run failed.
Dedicated-allocation controls: 22/24 translated, 23/24 clear-only passed.
Independent Vulkan clear-only and compute probe each passed 24/24 runs
(four configurations/run). A failure without dispatch or when resource ID
is null excludes AIR execution as a necessary condition, and the dedicated
control excludes pooled suballocation as a necessary condition. It does
not isolate the cause to UBWC. Keep all failures visible, no automatic retry,
do not disable compression globally or enable split storage in production.
The next task is to minimize the transfer clear/readback failure across
identical Vulkan setup, then finish the runtime storage synchronization.
No Vulkan validation layer available and no performance claims from these tests.

### CP2: validated transfer reproducer and driver-version gate

See [s23-xr10-driver-validation.md](s23-xr10-driver-validation.md).
Corrected the candidate split alpha image's missing TRANSFER_SRC usage;
assert both images permit transfer and storage. This fixed a Vulkan
contract violation, but old Turnip still exhibited RGB corruption.
Independent Vulkan clear/readback reproduced it without AIR, dispatch,
runtime or pooled allocation (2/12 baseline passes vs 12/12 noubwc).
Mapping before/after, removing GENERAL or COLOR_ATTACHMENT, reversing
copies, adding a transfer barrier and separating readback offsets did
not eliminate the defect.

Validation layer 1.4.368 is now available in an isolated Termux test
directory. Turnip 26.3.2 candidate passed 8/8 interleaved independent
clear/readback runs (26.0.6 5/8) and six full runtime suites with
validation, no compression override. But 26.3.2 consistently fails
the existing mixed ordered IOSurface test, even with noubwc (0/3 each,
26.0.6 3/3 each). Do not upgrade driver or activate production storage
yet. Next isolate that regression by comparing actual device capability
and render/attachment paths; retain both old and new driver gates.
No APK installation or app-UID validation of the new driver (ADB offline).

### CP2: preserve ordered attachment contents on input-slot changes

The six-draw mixed IOSurface regression turned out to hide a stale
destination read on old Turnip as well. Prefixes 2, 3 and 5 failed on
both versions; the final prefix passed only on 26.0.6 before the fix.
Corrected prepare_local_inputs: an input-mask change after drawing
must preserve attachment stores across an explicitly synchronized
rendering boundary even if the images already have GENERAL layout.
No extra boundaries between consecutive ordered draws. The exact
driver-internal cause is not yet isolated; this is a capability-path
correction, not a device-specific workaround.

Android ARM64 build passed. Permanent test now verifies every prefix
(384 pixels) and 0/1/1/2/3/3 rendering interruptions; original
framebuffer fetch (192 pixels) retained. Five complete ordered suites
passed on each of 26.0.6 and 26.3.2 with active Vulkan validation,
no layer messages, no UBWC override. New driver storage regression
also passed all 32 cases. The Termux mixed-render gate is satisfied;
app UID / guest gates still required before promoting the new driver.
Wireless ADB remains offline. Production storage binding and
synchronization still pending; no APK replaced.

### CP2: native compute encoder integration gate

The native compute path now has an independent split-write slot mask in
its content key and passes that mask to LoweringInputs.split_storage_writes.
Only statically bound, formatless write-only compute accesses qualify,
with unbound storage excluded. Generic storage_gap still refuses paired
storage, so render writes and declarations of unbound writes are not
silently treated as ordinary single-plane writes. Precompiled ordinary
kernels cannot take a split variant. Texture views are refused for the
candidate. Public texture creation still passes false to the internal
test-only candidate switch. The exercised allocation is a private 2D
image with one mip/sample/layer, shader-read and shader-write usage,
no render-target or pixel-format-view usage, and an owned alpha image.
Both are homed in GENERAL, with the regular upload, descriptor ownership
and retirement machinery. No separate shader cache version bump is
needed: the translator's split-write specialization already has its
own compile key, and the runtime content key now includes the mask.

New test split_storage_native_compute_encoder uses real Metal runtime
texture creation, pipeline states, compute encoders, serial dispatch
hazards, sampled two-plane reads and a normal blit into Shared buffers.
There are no raw Vulkan commands in this test. It checks ordinary
RGBA32Float -> paired XR10 -> ordinary -> paired pipeline rebindings
on one state (float4 and half4), ragged oversized dispatches, distinct
subsequent writes and intervening reads of both planes. The ordinary
texture's float values and final XR10 RGB words are exact; alpha is
checked through the sampled byte-to-float mapping within 1e-6 and RGB
sample decoding within 0.002. It also checks refusal of public unsplit
XR10 writes, of a precompiled ordinary function on a candidate pair,
and of a candidate view. Resources are dropped before commit; images
and descriptor slots must retire to zero. The new authored overwrite
AIR source is s23_split_storage_overwrite.ll.

Android ARM64 test and non-test library builds passed. Initial native
encoder version with a single write/read value passed 8/8 runs on each
of Turnip 26.0.6 and 26.3.2. The strengthened version with different
overwrite values and intermediate readback passed 6/6 on each, and
the final tightened write-only access guard passed once on each.
Per invocation: float and half cases, each 512 exact final RGB words,
1024 alpha samples across the two reads, 1024 decoded RGB triplets, and
512 ordinary RGBA32Float texels. 14 real dispatches; zero live image and
descriptor gauges after each case. All validated on SM-S918B with
Khronos validation active, synchronization validation requested and
no UBWC override. Both ordered regressions passed on both drivers;
full five-test split_storage_gpu suite passed on 26.3.2, plus all
three descriptor ownership usage combinations. Logs retained locally
in native-encoder-logs. The first test iterations exposed a missing
test read-sampler assignment and the correct refusal of get_bytes on
Private textures; tests now supply the read sampler and use a blit.

This is a native-encoder integration proof, not public split-storage
support. Write-only textures without sampled elements, dynamic/unbound
resource-ID writes, storage read_write, mip access, view/heap allocation,
render shader writes and render feedback, IOSurface-backed storage
and cross-queue/encoder lifetimes need separate qualification. The
older driver's independent intermittent transfer failure remains open;
do not infer reliability from passing this different workload.
No new driver installed, no APK updated, no guest system shader tested.
ADB remains unavailable; app-UID qualification of 26.3.2 is pending.
Next: extend negative and write-only binding tests and two-plane
IOSurface storage/synchronization contracts, then enable supported
creation only after the driver and real guest gates.

### CP2: in-place XR10 surface storage integration gate

The native compute path now has a test-only route for an XR10 texture
over the two disjoint planes of an ordinary Shared buffer, the same
two-plane representation used by the guest's IOSurface creation path.
The RGB plan takes formatless storage and the R8 alpha texture uses its
normal identity storage view. The separately mapped sampled alpha view
is retained, and the parent texture owns both descriptor elements.
Both images remain in GENERAL and have the same buffer hazard id.
The existing command/host coherence path covers the whole Shared
buffer. No new synchronization shortcut or copy is introduced.

Before binding either image, independently query both linear storage
plans and exact fit (including pitch, alignment, memory type and
dedicated allocation requirements). Check full allocation ranges
against the buffer length and against each other, not just logical
texel spans. Restrict the candidate to 2D XR10 of one level, sample and
slice, default swizzle, explicitly ShaderRead | ShaderWrite, ordinary
Shared memory and both planes in place. Refuse overlaps, invalid pitch,
out-of-range spans, imports, Managed copies and nonmatching linear
layouts. Public new_ycbcr_texture still passes false: no new capability
is exposed to the guest yet. Existing ordinary two-plane construction
and rendering remain unchanged.

New hardware test split_storage_surface_in_place_compute checks direct
GPU writes into the consumer's original buffer with distinct pitched
planes, partial coverage preserving untouched pixels, full overwrite,
sampled reads, subsequent host modifications, guard bytes outside
both bound image ranges, no copy-count increase and resource retirement.
Each invocation checks the initial content and three phases for each
of float4 and half4 (3584 pixel positions, exact RGB word and alpha
byte readback plus decoded sampled values). Invalid overlapping,
wrong-pitch and out-of-range plane layouts are rejected before creating
textures or consuming descriptor slots. The test only checks guard
bytes outside the full bound ranges; padding inside is not claimed
to have defined contents.

On SM-S918B both Turnip versions use RGB/alpha pitches 256/64 bytes,
offsets 65536/135168 and separate 4096-byte bound ranges in this test.
Final test: six of six full invocations passed on each of 26.0.6
and 26.3.2, with validation active, synchronization validation
requested and no compression override. The new driver passed the
full six-test split_storage_gpu group; both drivers passed both
ordered-rendering regressions. Android ARM64 test and non-test
runtime builds passed. Logs: surface-storage-logs. The old driver's
independent intermittent transfer failure is still open.

Guest bridge inspection confirms RtBuffer::new_texture_over_surface_plane
uses ycbcr_texture -> Buffer::new_ycbcr_texture for XR10 plane zero.
Guest pages may be pointer imports, dma-buf imports or rt-owned copies;
this run tests the rt-owned Shared-buffer in-place image representation,
not actual guest memory or the app UID. Before production activation,
qualify copied and imported plane ownership/writeback, including the
fact that Overs::before reaches both planes but Overs::after currently
marks only the named texture written. In-place pairs share the same
buffer id; copied/mixed pairs need a separate exact-span writeback
contract. Render-target/write combinations and write-only creation
also remain gated. No APK updated or driver installed; ADB unavailable.

### CP2: copied XR10 surface storage integration gate

The native compute encoder now names the separately backed alpha
texture as written along with its parent after a specialized paired
storage dispatch. Overs::before already visits both planes; the new
compute-only expansion of the written resource iterator makes both
images owe their copy back through the normal Overs machinery.
Blit and render bookkeeping is not changed: a blit of the XR10
texture's bytes still writes the colour words alone.

Test-only surface creation now qualifies both in-place and both-copied
pairs. The preflight checks both physical plans, the logical buffer
layout and either the full in-place memory requirement or the copied
pitched byte span, before binding either image. Copied pitches must
also be representable in VkBufferImageCopy::bufferRowLength. Both
spans must be disjoint and within the buffer. A pair with one in-place
and one copied image is deliberately refused in either direction until
its precise alias ranges and hazards are qualified; imported memory,
Managed copies and non-ShaderRead|ShaderWrite usage remain refused.
Public creation is unchanged.

The shared surface regression now has two entry points:
split_storage_surface_in_place_compute and
split_storage_surface_copied_compute. The latter uses actual
driver-nonnative pitches for both planes, not a driver identity switch
or a fake GPU copy. On SM-S918B the pitches are 260/68 bytes
(compared with 256/64 in place). Both modes check float4 and half4,
partial writes preserving untouched texels, full writes, host writes,
exact RGB words and alpha bytes, sampled reads and guard bytes.
For copied surfaces, every row's padding is checked as well. In
one command buffer, compute writes both planes, a blit snapshots the
original buffer (requiring both copies back), a second blit changes
the alpha row, and another compute encoder reads the updated pair
(requiring the stale copies in). The snapshot and final bytes are
checked independently. Both modes retain the overlap, out-of-range,
and mixed-layout refusal tests and zero retired texture/index gauges.
The exercised workload records 15 dispatches and 34 tracked image
copies in the copied case, 15 dispatches and no image copies in place.

A negative control binary temporarily omitted the compute alpha
writeback expansion: on Turnip 26.3.2 the copied case failed at the
first partial-write alpha texel (191, expected 0), while the in-place
case passed. The source change was restored before the final build.
Final v3: 6/6 invocations of both surface tests on each of Turnip
26.0.6 and 26.3.2 (24 test executions in total), with Khronos validation
active, synchronization validation requested and no UBWC override.
The full seven-test split_storage_gpu group passed on 26.3.2, and
both ordered rendering regressions passed on both versions. ARM64
test and non-test library builds passed. Logs: copied-surface-logs.
The older driver's independent intermittent transfer failure remains
open, despite these passing workloads.

The remaining IOSurface gate includes mixed pairs and actual guest
memory ownership. The new Turnip advertises external-memory dma-buf
and foreign-queue-family support, but not VK_EXT_external_memory_host.
The checked Termux session has no read/write access to the ordinary
dma heap nodes, and /dev/udmabuf is not visible. No imported allocation
was tested. The reims-vgpu copied-page path also needs guest/app-UID
qualification rather than assuming a test-owned Shared buffer is
equivalent to a live guest surface. ADB has no connected device.
No driver was installed, no APK updated, no public storage capability
enabled.

### CP2: mixed XR10 surface storage integration gate

All four placements are now qualified in the test-only surface path:
both in place, both copied, and either plane copied independently.
The preflight selects each plane's existing Unplaced policy separately
after verifying disjoint full allocation/copy ranges. No driver-specific
placement override is introduced. Ordinary public creation still
refuses paired storage.

TextureObject::in_place_span now returns a linear image's full bound
allocation range, including padding, when it fits inside the named
buffer. The conservative whole-buffer fallback remains for other
representations and legacy allocations extending beyond that buffer.
This affects copy tracking, not hazard identity. Disjoint sibling
images no longer spuriously invalidate one another. Compute Accesses
includes both physical hazard identities for a paired storage texture,
deduplicating equal identities; host-write detection also includes an
in-place alpha plane when RGB is copied. Both planes share the same
backing buffer for host coherence.

The four split_storage_surface_* tests retain the previous checks
and now use nonzero buffer offsets and two distinct Buffer objects
over the same block span for the snapshot and alpha-row blit. They
verify actual plane offsets, exact RGB/alpha bytes, sampled values,
guard regions, copied row padding, partial preservation, host updates,
GPU alias read/write, and zero texture/index gauges. Copy counts are
exact: 0, 17, 17, 34 for zero, one, one, and two copied planes in
the 15-dispatch workload. The negative control using the former
whole-buffer span (on 26.3.2, v1, zero buffer offset) produced 21
copies instead of 17 for each mixed case; pixel comparisons still
passed. This proves an avoidable copy cost, not by itself a pixel
corruption bug. The control was restored before v2.

Results with active Khronos validation, synchronization validation
requested:
- v2: all four surface modes passed 4/4 invocations on 26.3.2.
  On 26.0.6, 2/4 invocations passed; two had RGB sample mismatches
  (one both-copied subsequent host update and one RGB-copied initial
  read; code zero decoded as -0.7529412, raw backing bytes correct).
  Both mixed alpha-copied and in-place tests passed every time.
  Old-driver diagnostic TU_DEBUG=noubwc passed 4/4 full surface suites.
- v1: existing over_aliases, over_reads, over, copy_over groups
  passed on 26.3.2 (14 tests total). Some inapplicable device paths
  are explicitly not exercised by those tests. Both ordered regressions
  passed on both drivers with v2.
- A separate low-level regression appeared on 26.3.2: v2 full
  split_storage_gpu group 8/9, with dedicated GPU readback showing
  256 wrong RGB pixels, alpha correct. Isolated A/B on the previous
  copied-surface-v3 binary 5/5, current mixed-storage-v2 3/5.
  One isolated failure was the nil-resource case, which should not
  change the clear. This test does not use surface copy/hazard
  bookkeeping, and cause is not yet isolated. Its early assertion
  also leaked a test-owned pipeline (VUID-vkDestroyDevice-device-05137).
- v3 changes only diagnostic assertion timing: collect readback
  mismatches across all cases, retire pipelines/images/descriptors,
  then fail, so mismatch does not itself produce a leaked pipeline.
  Four isolated dedicated readback runs passed with default settings,
  four with diagnostic noubwc, and final full group passed 9/9.
  The separate four-mode suite also passed 4/4 tests. These passes
  do not erase the earlier failures or qualify the new driver.
  No global UBWC override is adopted.

Android ARM64 test/non-test builds passed. Logs: mixed-storage-logs.
Next: isolate the remaining transfer/readback instability and qualify
actual guest backing ownership (the Android app and imported memory
are not tested; ADB remains unavailable). The app-local candidate
driver is not installed. No APK updated. Production split storage,
render-target/write combinations and imported allocations remain gated.

### CP2/CP4: private Turnip 26.3.2 staging and compression diagnostic

Prepare the app-local driver in parallel with the remaining IOSurface
gate. Extracted 26.3.2 ICD from the previously verified Termux package;
the current installed generic loader is 1.4.352. Recursively collected
21 Bionic libraries, using only the extracted ICD and its exact
DT_NEEDED closure from the current Termux prefix. Source hashes
verified after transfer to Kali; staged hashes recorded locally.
The staged directory is build/turnip-26.3.2 (about 23 MiB), separate
from the older package. No binaries are committed.

stage-turnip.py now verifies the exact private dependency graph,
ARM64 ELF shared-library headers, SONAMEs, sole $ORIGIN search path,
absence of glibc versions, and reachability from loader and ICD.
The APK script verifies the staged directory before deleting its
previous build output. Both old and new 21-library closures passed;
negative controls for missing dependency, host RUNPATH, incorrect
SONAME and unreachable library were refused. No APK rebuilt.

M2V_TEST_VULKAN_LOADER selects an explicit absolute loader path in
the runtime test helper, preserving the default selection otherwise.
The new private package passed all four surface modes under active
Khronos validation (the diagnostic layer's C++ dependency also
renamed in the separate test directory, not shipped in the APK),
with LD_LIBRARY_PATH unset and no UBWC override. Existing GPU-host
and C harness binaries from the earlier Android build also passed
the isolated loader smoke test using only the staged directory in
LD_LIBRARY_PATH: strict refused missing calibration; compatibility
started and listened with wire 3 and 1024 MiB cached surface RAM;
C harness reported ok. This qualifies loader packaging and smoke
startup under Termux UID, not current host rebuild, app UID or guest.

The independent Vulkan clear probe now reproduces RGB corruption on
26.3.2 with no runtime, AIR or IOSurface: private package 3/8 passing
64-configuration runs, original Termux-path ICD 3/6. Diagnostic
TU_DEBUG=noubwc passed 6/6 in each package. Thus packaging is not a
necessary condition for failure. All these runs had validation active,
sync validation requested, and no validation errors reported.

Added four independent diagnostic modes using the advertised
VK_EXT_image_compression_control feature. Query matching image
format properties, request VK_IMAGE_COMPRESSION_DISABLED_EXT
only on the selected plane(s) and verify actual per-image compression
properties via vkGetImageSubresourceLayout2EXT. No runtime-wide
compression override; no production implementation change. The
extension documents disabling compression as a diagnostic operation:
https://docs.vulkan.org/refpages/latest/refpages/source/VkImageCompressionFlagBitsEXT.html

Seven runs per mode (64 pairs / 32768 pixel positions per run) on the
private 26.3.2 package, without TU_DEBUG:
- default compression: 5/7 passed, two failures of 512 pixels;
- RGB-only disabled: 7/7 passed;
- alpha-only disabled: 6/7 passed, one failure of 512 pixels;
- both disabled: 7/7 passed.
Default RGB images reported DEFAULT (no fixed-rate compression);
alpha already reported DISABLED on every image. Selected RGB
images reported DISABLED on every image. Final rebuilt probe
(retire all cases even if requested compression properties differ)
passed once in each mode. All runs used validation. The targeted
RGB result narrows the likely cause but does not prove a specific
internal driver defect or establish a production workaround.
Further independent driver investigation and broader workload
qualification are needed before enabling split storage or choosing
a release driver. Logs and test package: turnip2632-test on phone.
ADB remains unavailable, imported/actual guest memory is untested.
Installed APK, packages and global settings unchanged.

### CP2/CP4: shader-free patterned transfer and readback diagnosis

The independent Vulkan probe now creates no shader module, compute
pipeline or descriptors in clear/transfer-only modes. In the new
patterned modes, 15 different exact packed colors cycle through 64
image-pair allocations (31/32 wide, height 16). The host poisons
the entire readback range with 0x5a before each submission; the
comparison reports per-plane mismatches, actual/expected values and
remaining poison. The upload case uses disjoint host source and
readback ranges in the same coherent buffer, and writes via
vkCmdCopyBufferToImage instead of vkCmdClearColorImage.
Other modes allocate just RGB, separate clear/transition from
readback with a completed submission boundary, copy into host-visible
linear images instead of a buffer (map using reported row pitches),
or read the same images by both paths and check each against the
reference. An additional mode requests disabled compression only
for RGB via the previously qualified diagnostic extension.

SM-S918B, staged Turnip 26.3.2, active Khronos validation, sync
validation requested, no process-wide compression override:
- v1 six runs each: clear pair 5/6, single RGB clear 6/6,
  upload pair 0/6, separate submissions 3/6. Wrong RGB values
  included zero instead of the expected nonzero packed word.
  Alpha matched; none of the mismatching positions retained
  host readback poison. This rules out simply leaving those
  destination bytes untouched, not all other transfer faults.
- v2: initial plus four interleaved runs of single RGB upload,
  upload with linear readback and RGB-only uncompressed upload all
  passed (5/5 each). Ordinary paired upload also passed the
  four interleaved runs, despite the v1 failures.
- v3: paired upload 3/4; one run failed with 43 bad RGB pixels.
  Dual read passed 4/4; both paths agreed and matched reference.
  Final interleaved eight-mode matrix passed six modes but failed
  single RGB upload (512 bad pixels) and linear readback
  (5952 bad RGB pixels). Thus neither eliminating alpha nor reading
  via a linear image reliably avoids the problem.
- Final v3 A/B, six alternating paired-upload runs per mode on
  the same executable: default compression 0/6 passed (2226,
  1808, 512, 1481, 2553, 6112 RGB mismatches); per-image disabled
  RGB compression 6/6 passed. No alpha mismatches, poison left
  or validation messages reported. The compression query confirmed
  disabled on every selected RGB image. This strengthens the
  evidence for a compression-related fault; it does not identify
  the internal driver bug or a production solution.

Ordinary compute regression (v2) passed all four configurations;
legacy clear (v3) passed all 64. New stress-pattern-transfer.sh
runs the eight diagnostic modes interleaved, checks active validation
and full results including dual-read counts, retains logs and exits
nonzero for failures or skips. Verified on the final matrix.
Logs in turnip2632-test on the phone (pattern-*, matrix-v*, final-ab-*,
final-pattern-matrix). Build ARM64 probe passed. No runtime policy,
driver installation or APK change. Next: driver-side analysis of
the compressed RGB transfer path (including upload, metadata and
readback) rather than adopting single-plane or linear readback as
a workaround. Actual guest memory and app-UID qualification are
still blocked by unavailable ADB.

### CP2/CP4: app UID qualification and real host-page fallback

ADB was restored on the user's Samsung SM-S918B by reconnecting to
the current wireless-debugging port. The candidate 26.3.2 private
loader/ICD, 21-library closure and separate validation layer were
staged in an isolated files/dev/s23-gpu-test/turnip2632-qual
directory under dev.idroid.panel. No APK install, guest launch or
guest-root modification. With the actual app UID (run-as), no
LD_LIBRARY_PATH, no TU_DEBUG, and active Khronos validation:
- all four split-storage surface modes passed; full nine-test
  split_storage_gpu group passed, with 0/17/17/34 copy counts;
- six alternating shader-free paired-upload tests per compression
  mode: default compression 5/6 (496 wrong RGB pixels in one run),
  diagnostic RGB-only disabled 6/6. No alpha mismatch or validation
  error. The intermittent compression-related fault therefore also
  exists under the application UID, not just Termux.

Added reims-vgpu test
xr10_surface_over_host_pages_merges_both_planes_on_vulkan. It calls
the real new_buffer_over_host_memory import path, without forcing a
refusal, for 256 KiB of writable aligned host pages. On this device
both pointer and dma-buf routes are refused and reims-vgpu's existing
copy fallback is selected. It creates a 32x16 format-550 texture via
new_texture_over_surface_plane with b3a8 facts and independent
132/36-byte pitches, checks that the texture holds the same copied
pages, clears/stores both planes twice through the normal render
encoder, then changes a host RGB word and blits the texture out.
The complete host allocation is checked after each clear and read,
including all row padding and guards. Four commits sync the copy,
read-only blits merge no writes, and the actual deallocator runs.
Under the app UID the byte comparisons passed, 5120 bytes merged
back and 12 image copies counted. This is a real host-page import
fallback, not a live IOSurface from guest iOS, not a test of direct
Vulkan external memory, and not yet a paired compute write through
the bridge. The public shader-write allocation gate remains closed.

Validation on the bridge's first run exposed pre-existing invalid
linear subresource layout queries during device-capability discovery
for D16 and S8 (COLOR aspect). The first fix selected the physical
aspect, but a full bridge retest found the remaining invalid
D24_UNORM_S8_UINT query for a stencil view. Final fix in
metal2vulkan linear_layout selects the single physical aspect and
returns no linear layout for combined depth/stencil images
(VUIDs 00997, 04462, 04463:
https://docs.vulkan.org/refpages/latest/refpages/source/vkGetImageSubresourceLayout.html).
The existing conservative 16-byte alignment answer is used when no
layout is available; no new buffer-backed depth/stencil capability.
The new validated alignment regression queries all seven depth and
stencil Metal formats; all passed on 26.3.2, as did the four surface
modes. Rebuilt final reims-vgpu ARM64 release test passed three
repeats under Termux with no validation messages. Earlier app UID
bridge byte comparisons passed but had the now-addressed startup
validation errors. The final bridge binary was not rerun under app
UID because wireless debugging went offline and no ADB listener was
available on the last check. Both patches replay exactly.

Remaining: actual guest IOSurface / paired compute bridge proof,
compression fault in Turnip, app UID repeat of final bridge and
production activation. No global compression override, APK update
or installed-driver change.

### Local S23 test APK 0.1-s23-test2 (version code 2)

User approved installation of a local test update before all CP2/CP4
gates close. Public Buffer::new_ycbcr_texture can now select the
qualified paired XR10 storage allocation only for exact ShaderRead
| ShaderWrite usage and explicit M2V_ENABLE_XR10_SURFACE_STORAGE=1.
The existing checked runtime-owned Shared memory, disjoint spans,
shape, index and format-feature conditions remain mandatory.
Private paired allocation remains test-only, direct external-memory
imports and Managed copies remain refused, and other dispatch/
render/view restrictions remain intact. The Android GPU host
environment sets the opt-in for this local test build; a file
no-xr10-storage beside the gpu directory disables it on next boot.
The test filter exercised the actual public allocation entry point
with the opt-in on Turnip 26.0.6: four tests passed, including both
float/half paths, exact copy counts and alias tests; validation had
no reported errors. This does not constitute a live guest shader test.

Rebuilt Android kernel, GPU library, compiler helper and host;
reused the existing wire-3 guest bundle, audio and installer assets.
The existing Turnip package (26.0.6) was retained byte-identical
(all 21 libraries); 26.3.2 remains experimental. Signed APK
verified against the previous signing certificate and ZIP checked.
Local APK SHA-256:
91ee51527c88e3b37053f64fba96c0b105aa6ffb7bac965b31a3c48ab55eee10.
Previous APK preserved in build/apk-backups/idroid-before-7e3877e.apk
(SHA-256 e32d5dbea37f78ede683d6fb37751a924f05cb549521c40472dce1df58e68036).
ADB install -r succeeded on SM-S918B at 22:39:52 local time,
2026-12-10; package manager reports version code 2 and
0.1-s23-test2. Same app UID and existing files/root directory
confirmed before and after. No uninstall, data clear, or guest
file overwrite performed during installation. Existing guest
launch, actual shader coverage, interface and performance are
awaiting user testing. This is not a public release or a claim that
compression artifacts are fixed.

### S23 test2 live-log follow-up / test3 candidate

The test2 boot (2026-12-10, 23:11 local device time) selected the
app-local Turnip after the expected system Vulkan floor refusal.
GPU-host and ikernel remained alive. Saved logs show nine SurfaceBlock
(0x109) unsupported replies and a first StorageElement refusal for
backdrop_capture_compute_tile_lph, slot 1, format RGB10A82PXR10,
case Absent, backing Texture. The Shared surface opt-in was present
in the real host environment. Backing Texture is not proof of
an IOSurface nor proof of a standalone Private allocation: it also
covers other images, including heap textures. Spotlight was killed
(signal 9); Android logged memory-pressure events, but the reason
for that particular kill was not established. No relevant Android
crash-buffer entry was found. Precision notes are not failed pipeline
creation. Absence of the earlier luma_boost refusal in this capture
does not qualify that draw.

Enable the previously validated standalone Private XR10 allocation
through Device::new_texture only when the explicit
M2V_ENABLE_XR10_PRIVATE_STORAGE=1 switch is set, the descriptor
has exact ShaderRead | ShaderWrite, Private mode and an index,
and the existing split_storage_plans accepts the shape and the full
physical image usage. The Android test candidate sets the switch
alongside the Shared surface switch; no-xr10-storage disables both.
The existing generic storage refusals, specialized write-only
formatless static-slot interface, and unsupported heap, write-only
allocation, render-target and view combinations remain gated.
Unsupported plans retain the original ordinary texture path.
The runtime now emits at most 16 storage-refusal reports with
descriptor, slot, access, storage read, formatless/unbound flags,
pair availability and allocation origin, and at most 16 successful
paired dispatch-recording reports with function name and slot mask.
Recording is not GPU completion.

ARM64 native compute regression with public Private allocation on
and off passed on both Turnip versions in the initial run. Added
checks that the switch leaves other usages on the original path.
Final old-driver suite passed 7/7 (native, four Shared placements,
two ordered-render tests). The newer driver again failed the native
half sampled read (zero code, decoded -0.7529412, expected
-0.2509804) and one both-copied surface partial-write RGB comparison
(zero instead of 602933624); the other three surface cases and both
ordered tests passed. These are consistent with the previously
reproduced intermittent RGB faults, not proof of the underlying
cause. Final v3 diagnostic binary passed native float/half on old
driver with both switch values. Tests ran under Termux with the
validation layer and without a compression override. The real
backdrop kernel's descriptor and success remain to be observed.

The verbose GPU-host report now separates WaitCompletions long-poll
wall time from other RPC wall time, counts completed records and
records with valid GPU timestamps. This corrects the interpretation
of the 74.7 s, 34.7 s and 28 s accumulated waits in test2: the wait
is a blocking notification service, and durations can overlap.
They are not measured GPU execution latency. The new bounded
SurfaceBlock preflight diagnostics distinguish non-surface-RAM
scalar counts, unsupported caching/page-run/ID conditions and
invalid extents/alignment. Refusal may trigger the existing copy
fallback, not lost content. No surface allocation or scheduling
policy changed. Host compiled with existing -Werror.

Rebuilt ARM64 release GPU library, compiler helper and host;
reused the unchanged kernel and wire-3 guest bundle. Test3 candidate
versionCode 3, versionName 0.1-s23-test3, 20607408 bytes, SHA-256
aed7de78d7064fba4e9ebfef8435dee5e54d6632085040561d125fceff6912fa.
Same signing certificate and previous 21-library Turnip 26.0.6
closure verified byte-for-byte; APK archive verified.
Prior test2 APK preserved in build/apk-backups/idroid-0.1-s23-test2.apk.
Candidate at build/apk/idroid.apk, not installed or booted in this
work unit. The live test2 session was not stopped, and guest data
was not modified. Private logs remain on the device, not in Git.

### CP2: paired XR10 storage read_write lowering

Test3 was installed with adb install -r on 2026-12-11 at 02:13:50
local time; app UID and files/root remained present. The live logs
of the next boot established the real backdrop_capture_compute_tile_lph
requirements: slot 1 is access=ReadWrite, storage_read=true,
formatless=true, unbound=false. Its descriptor is Private 2D
RGB10A82PXR10, one mip/layer/sample, default swizzle, usage
ShaderRead | RenderTarget | BlockWritesOnly. Both own-image
(1216x2560) and heap images (492x198, 36x36, 420x18) occur.
A separate refusal was slot 0's RenderTarget-only usage. The
test3 Private write-only gate does not cover these resources.
510 completion records were reported, none with GPU timestamps.
SurfaceBlock refusals were the 3/4 scalar-count request rather
than the 8/5 surface-RAM path. The earlier guest SIGKILLs have
not been attributed to a definite cause. Logs remain local.

Implemented a separate opt-in LoweringInputs.split_storage_read_writes
variant with distinct persistent key (the original write-only variant
is unchanged). The static 2D level-zero read_write slot uses
formatless storage loads of both actual UNORM images. Check the
profile's descriptor capacity and storage/read/write feature bits
for A2R10G10B10_UNORM_PACK32 and R8_UNORM. Both images are loaded
only inside the live-slot and joint extent guards; nil or either
plane out of range yields zero. Combine RGB and the alpha red lane,
recover integer codes by rounding, use the existing XR
code-to-value conversion (including half narrowing), and reuse
the paired write implementation. No atomics, level views, explicit
sampler addressing or device-coherent variant enabled. This
translator work is not yet a runtime allocation/dispatch change.

Host translator tests executed with llvm-as-22 and spirv-val:
split_xr_storage group 3/3, and function_keys_cover_their_inputs
passed. New interpreter case covers all 1024 RGB codes, all 256
alpha bytes, float/half, a narrower alpha plane and nil, with
same-slot read/write and ordinary output. The real saved Lavapipe
profile properly refused the unsupported RGB storage format;
use the saved AMD 780M RADV profile for positive tests. Removing
the alpha format's actual storage-read bit is a negative control.
The compiled SPIR-V also passes validation. A first invocation
without the explicit LLVM executable was a skip, not a pass.

Queried the actual two Turnip ICDs using vulkaninfo: 26.0.6 and
26.3.2 both report shaderStorageImageReadWithoutFormat=true and
read/write-without-format and storage-image bits for both required
physical formats. Added authored float and half AIR fixtures
s23_split_read_write_{float,half}.ll and hardware regression
translated_split_storage_read_write_gpu. The raw Vulkan diagnostic
uses actual runtime images, descriptors and linked AIR pipelines,
dedicated memory, initial codes (384,894,129; alpha 255), and
transforms (0,1,-0.5,1) to (1,-0.5,0,0.25). Oversized dispatch
and 4 matched/narrow-RGB/narrow-alpha/nil cases per numeric type.
Exact raw RGB/alpha comparisons and zero retirement gauges.
Both ICDs' first runs passed 8/8; three runs per ICD yielded 2/3
complete successful runs each (23/24 individual configurations
per ICD). Old failure: half RGB width31/alpha32, 217 zero words.
New failure: same configuration, 496 words c0000000 instead of
37e20580. Alpha matched, no VUID/synchronization errors reported.
These are consistent with the previously reproduced intermittent
RGB faults; the cause in this test has not independently been
localized. No UBWC override. Actual linked modules from the phone
pass spirv-val --target-env vulkan1.3. Tests were under Termux UID,
not a new app installation. Logs in split-storage/turnip2632-test
rw-v1-* and readwrite-formats-*; original app untouched.

Next: connect the new variant to native compute binding and hazards
with per-plane read capability, qualify GENERAL-home storage +
render attachments and feedback, heap size/alignment/aliasing,
and then the actual backdrop kernel. The other slot's usage
refusal needs its own semantic investigation. Do not blanket-
enable RenderTarget or heap storage to get past the refusal.
No new APK, production gate remains unchanged.

### CP2: native compute dispatch of paired XR10 read_write

Connected the translator's split_storage_read_writes input to the
function-backed compute runtime. Chroma now carries a separate
split_read_writes mask in its content key; the compiler receives
that mask as the per-slot read_write lowering input, independently
of split_writes. Selection requires an actual ReadWrite access,
a storage read, a formatless slot, no unbound storage, and the
explicit M2V_ENABLE_XR10_READ_WRITE=1 opt-in. The candidate must
already have both storage views, a standalone Private allocation
(no heap, named/buffer-backed or separately answered plane),
the exact A2R10G10B10_UNORM_PACK32 and R8_UNORM physical formats,
STORAGE usage, GENERAL homes and the format-specific storage-read
capability of both images. All generic storage refusals remain.
The existing pipeline specialization and command-buffer lifetime
and serial hazard machinery are used, not a bypass. Recording
diagnostics identify write and read_write masks separately.
The Android application does not set the new switch.

Added split_storage_native_read_write_encoder using the real
function-backed compute pipeline, authored AIR float/half fixtures
from the preceding step, normal texture binding and serial command
encoder, and normal blit readback. For each numeric type the test
initializes a paired and an ordinary RGBA32Float image, rebinds the
same RW state ordinary/paired/ordinary/paired, runs two dependent
read-modify-write operations per image, samples the final paired
texture and copies both RGB and ordinary results to Shared buffers.
It compares 512 exact packed RGB words, 512 alpha samples, decoded
RGB and the ordinary float4 results with an independent CPU
reference (including half rounding). The oversized grid is
35x17, local 8x8, and sampled read covers the full 32x16 extent.
Four paired launches are counted per type; the resources are
released before completion, then texture and descriptor gauges
must retire to zero. With RW disabled the test requires the
existing StorageElement refusal. With RW enabled it also requires
the precompiled ordinary function's TwoPlaneUse refusal.

On S23 Ultra/Adreno 740, Termux UID, validation enabled with
synchronization validation requested, no TU_DEBUG:
- v1 opt-in off: both numeric types retained refusal on 26.0.6.
- v1 enabled: 4/4 complete runs on 26.0.6, 3/3 on 26.3.2;
  each ran both numeric types, 14 actual dispatches.
- v2 uses Device::new_texture with the existing Private allocation
  opt-in enabled, instead of only the internal helper. On both
  drivers the native read_write case passed, as did the previous
  native write case, four Shared placement cases (0/17/17/34
  tracked copies), and two ordered-render regressions: 8/8 each.
  No reported validation errors in these runs.
- ARM64 test build and non-test cargo check successful. Patch
  replay matches all working-tree blobs.

Device logs: split-storage/turnip2632-test/native-rw-v1-* and
native-rw-v2-*. These successful runs do not establish that the
previous intermittent RGB corruption has been resolved. ADB was
not connected at the final check; no new app-UID qualification,
APK build/install or guest-data change.

The actual test3 backdrop kernel still needs renderable storage
and heap-backed allocation. Existing usage_taken correctly
interprets BlockWritesOnly as ShaderWrite, so the real descriptor
ShaderRead|RenderTarget|BlockWritesOnly must qualify both render
attachments and paired storage rather than be rewritten to a
different guest usage. Next qualify GENERAL-home RGB and alpha
rendering, including local reads/feedback and render-to-compute
and compute-to-render visibility. Then ensure the heap size/alignment
query uses the identical paired plans as allocation (both physical
memory requirement ranges), qualify aliasing and re-use, and test
the real guest shader. Do not blanket-enable these cases.

### CP2: renderable standalone XR10 storage and ordered fetch

Added an independent experimental M2V_ENABLE_XR10_RENDER_STORAGE=1
allocation gate to Device::new_texture for standalone indexed
Private RGB10A82PXR10. The two exact eligible usages are
ShaderRead|RenderTarget|BlockWritesOnly (the live backdrop
descriptor) and ShaderRead|RenderTarget|ShaderWrite. Preserve
the original Metal descriptor; usage_taken supplies ShaderWrite
for BlockWritesOnly as before. Both physical optimal image plans
must support the complete usage, STORAGE, SAMPLED, COLOR_ATTACHMENT,
INPUT_ATTACHMENT, and formatless read/write. Require dynamic local
read and ordered color. Keep both physical home layouts GENERAL.
The renderable pair can execute the already qualified static
ReadWrite compute variant under its independent opt-in. The
existing local-read render pass and hazard/lifetime logic are
used, not a new copy or layout workaround. Legacy sampled
framebuffer fetch requiring an alpha plane permanently at home
in the feedback layout remains refused; this is not universal
attachment feedback support. Heap, Shared render-storage, views,
unknown usage and RenderTarget-only resources are not newly
qualified. The Android app sets neither new opt-in.

Added split_storage_render_read_write_transitions. It queries both
physical plans at the actual logged 1216x2560 backdrop extent
without allocating or dispatching at that extent. On 8x8 images
it tests clear/store -> read-modify-write -> LOAD/store ->
two ordered framebuffer-fetch draws -> read-modify-write, all
in one normal command buffer with sampled and raw RGB snapshots
after each phase. Real authored AIR RW shaders and the existing
public framebuffer-fetch fixtures run through the native encoders.
The raw RGB/alpha-code checks are exact at clear, compute and
load/store stages; allow two codes of render rounding after the
two ordered draws, and independently compare compute results
against the observed preceding snapshot. Verify the input-slot
mask 0b11, no legacy fetched/planes_fetched entries, GENERAL homes,
actual attachment/storage usage, seven paired dispatches per
case and zero retired texture/descriptor gauges.

S23 Ultra/Adreno 740 (Termux UID, validation enabled with
synchronization validation requested; no TU_DEBUG):
- v1: actual BlockWritesOnly usage, float and half; 4/4 runs
  on 26.0.6 and 3/3 on 26.3.2.
- v2: both eligible usages, both numeric types (four complete
  cases per invocation, 1280 checked texel snapshots). Public
  allocation with the gate on and internal test allocation with
  the gate off passed on both drivers. Public allocation remains
  ordinary with the gate off, and unqualified usages remain
  ordinary or refused even when enabled. Guest-sized plan
  query passed on both drivers.
- Regression with all opt-ins on: old driver 8/8 (native RW
  and write, four Shared cases, two ordered-render cases).
  New driver 6/8: the native write test read all-zero ordinary
  RGBA32Float at 0,0 instead of its expected initializer, and
  mixed RGB-copied surface failed the alias-write sample (-.7529412
  vs -.2509804). Both failures passed on isolated repeat with
  render-storage off and on. Do not attribute the ordinary
  RGBA failure to UBWC or the new option without further proof.
  No reported validation errors in these logs. The new driver
  remains unqualified for a production update.
- Android test build and non-test cargo check passed; patch
  replay identical.

Logs: split-storage/turnip2632-test/render-rw-v1-* and
render-rw-v2-*. No APK update or guest modification; ADB
not connected at the final check. The next required gate is
heap allocation: matching memory requirements for both
physical plans, disjoint ranges, placement and alias transitions.
Then validate actual guest shaders, including the independent
RenderTarget-only storage refusal. The ordered local-read proof
does not qualify legacy sampled framebuffer fetch.

### CP2: placed Private heap XR10 read_write

Added independent M2V_ENABLE_XR10_HEAP_STORAGE=1 for the exact
previously qualified render/storage usages of indexed Private
RGB10A82PXR10. The size/alignment answer and indexed heap allocation
select the same paired optimal plans, with the same ordered-local-
read and physical format checks. Combine the memory type masks,
both dedicated-allocation requirements and both alignments;
alpha starts after the RGB requirements rounded to alpha alignment
and buffer/image granularity. Preflight the complete pair against
the heap and block before making either image. Only actual runtime
Private heap blocks qualify. Existing ordinary, view-only,
Shared, imported and unsupported heap paths are not enabled
for paired RW. The existing heap placement spans both physical
images, and its alias moves already transition both from UNDEFINED
to the common GENERAL home. The RW dispatch additionally requires
a real tracked placement and the heap opt-in; the Android app
does not yet set the three new RW/render/heap switches.
The view-only allocation path remains ordinary; the heap size
answer is selected by descriptor, not by an index, so it reserves
the paired requirements for candidate descriptors.

Generalized split_storage_render_read_write_transitions for
split_storage_heap_read_write_transitions. The latter uses the
public heap API, a nonzero heap offset, two pairs at the same
placement, a non-overlapping RGBA8 neighbour, and a buffer
overlapping alpha alone. Reject undersized and misaligned ranges
before any texture/descriptor gauge changes. Require exact
physical requirement sizes, links covering the alpha-only
overlap and no link to the neighbour. With both numeric types
and both eligible usages, run eleven render/RW snapshots
including two ordered framebuffer-fetch draws, full pair
handovers A->B->A, then a buffer overwrite of alpha memory,
full clear and RW of A again. Require exactly six physical
heap moves (three handovers), unchanged magenta neighbour,
16 paired dispatches per case, expected RGB/alpha codes,
and retired resource gauges. This does not claim that aliased
contents survive a handover; each reused pair is initialized
before its next RW. Releasing all resources and the heap block
is checked.

On S23 Ultra/Adreno 740, actual allocation/retirement succeeded
for all three heap extents seen in the test3 guest log:
492x198 size 544768/align4096/alpha offset430080;
36x36 size24576/align4096/alpha offset16384;
420x18 size77824/align4096/alpha offset61440.
Both ICDs gave the same answers. No full-size dispatch or guest
bridge replay was performed for these extents.
The smaller 8x8 pair uses 8192 bytes, align64, each plane4096.
v1 full pair alias test: old4/4, new3/3 runs.
v2 alpha-only overlap and logged extent allocations: old3/3,
new2/2 runs; each has four actual cases, 704 snapshots' texels
per case, neighbour also checked. All earlier regression groups
passed in the v2 matrix on both drivers (9/9 each: standalone
render/RW, native write/RW, four Shared cases, two ordered
render cases). v3 final avoids duplicate plan query on successful
size queries; one complete heap test per driver passed.
Validation enabled, sync requested, no TU_DEBUG, no reported
validation errors. ARM64 test and non-test builds and exact
patch replay pass. Logs: split-storage/turnip2632-test/heap-rw-v*.
The earlier intermittent RGB/RGBA failures are not resolved
by this result. ADB was disconnected; tests ran under Termux.
No APK or guest modifications.

Next: validate the guest bridge's size query and allocation
descriptor consistency, activate the narrowly qualified switches
in a local test APK on the previous driver, and inspect live
backdrop shader logs. The independent RenderTarget-only slot
refusal and legacy sampled framebuffer feedback remain open.
