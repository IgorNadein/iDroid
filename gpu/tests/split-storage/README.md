# Split XR10 storage feasibility probe

This independent Vulkan compute probe checks the two actual physical formats
used by RGB10A82PXR10: A2R10G10B10_UNORM_PACK32 and R8_UNORM. It queries both
formats' storage and formatless-write bits and combined image usage, then
writes to separate identity-swizzled storage views in GENERAL. A compute-to-
transfer barrier and transfer-to-host barrier precede the CPU comparison.

It exercises optimal and linear tiling, with storage/sample/transfer usage
alone and combined with color/input attachment usage. Each configuration
writes 512 texels across varying negative/positive XR RGB values and alpha
values, including clamping. The CPU compares the entire packed RGB word
(including zero padding) and alpha byte, not an approximate screen image.

Formatless writes are necessary for the actual A2R10G10B10 packed color
format, rather than incorrectly declaring the typed Rgb10A2 image format
corresponding to A2B10G10R10. The probe requires Vulkan 1.3, the enabled
shaderStorageImageWriteWithoutFormat feature and each format's feature bits.

Build on Kali using the NDK and on Termux using glslangValidator:

    ANDROID_NDK=/path/to/ndk gpu/tests/split-storage/build.sh native
    gpu/tests/split-storage/build.sh shaders

Copy the executable and SPIR-V module to the phone. For the existing Termux
Turnip installation:

    LD_LIBRARY_PATH="$PREFIX/lib" \
      VK_DRIVER_FILES="$PREFIX/share/vulkan/icd.d/freedreno_icd.aarch64.json" \
      ./probe write.comp.spv

SM-S918B / Turnip Adreno 740: 4 configurations, 2048 pixels, zero mismatches.
A status 77 means no tested configuration was available. Unsupported
configurations are printed and skipped, not counted as successes.

This is a test of Vulkan hardware and a mathematical XR encoding reference,
not a translated Metal kernel or an actual IOSurface. It does not test
feedback-loop usage, inter-dispatch sampling, conflicting writes, external
memory imports or Metal's float/half conversion behavior. Those remain
runtime integration requirements.

## Translated AIR runtime integration test

The patched metal2vulkan runtime additionally contains
`texture::split_storage_gpu::translated_split_storage_gpu_readback`.
Unlike the independent GLSL probe, it builds the actual AIR-to-SPIR-V
pipeline for the device and binds the real runtime descriptor arrays.
Production texture/encoder support is deliberately not enabled.

Build from the iDroid checkout on Kali:

    export PATH="$HOME/.cargo/bin:$PATH"
    export RUSTUP_TOOLCHAIN=nightly-2026-11-03
    export ANDROID_NDK="$HOME/Android/Sdk/ndk/29.0.14206865"
    export CARGO_BUILD_JOBS=2 CARGO_PROFILE_DEV_DEBUG=0 CARGO_PROFILE_TEST_DEBUG=0
    export RUSTFLAGS='--cfg m2v_gpu'
    source gpu/env.sh
    cd work/src/metal2vulkan
    cargo test --target aarch64-linux-android -j 2 -p metal2vulkan-runtime --lib --no-run

Assemble the authored fixtures in
`crates/metal2vulkan-validation/fixtures/public/engine/`:

    for kind in float half; do
      llvm-as-22 "crates/metal2vulkan-validation/fixtures/public/engine/s23_split_storage_$kind.ll" -o "s23_split_storage_$kind.bc"
    done

Copy the test executable printed by Cargo and both bitcode files to a
device test directory. In Termux, with the executable named runtime-test:

    export TMPDIR="$PREFIX/tmp"
    export LD_LIBRARY_PATH="$PREFIX/lib"
    export VK_DRIVER_FILES="$PREFIX/share/vulkan/icd.d/freedreno_icd.aarch64.json"
    export M2V_ALLOW_UNCALIBRATED_GPU=1
    export METAL2VULKAN_TEST_UNVALIDATED=1
    export M2V_TEST_SPLIT_AIR_DIR="$PWD"
    export M2V_TEST_SPLIT_SPIRV_DIR="$PWD"
    ./runtime-test translated_split_storage_gpu_readback --nocapture --test-threads=1

The two test-specific directory variables select preassembled fixtures
and optionally dump linked SPIR-V (split-float.spv and split-half.spv).
Without the fixture directory the test assembles the embedded AIR source
using the available LLVM assembler. For app-UID tests, stage the same
executable and fixtures in the app's development test directory and use
its packaged Turnip library path/ICD JSON and writable TMPDIR with run-as.
Do not place test files in the guest root.

The extended test covers eight combinations, exact readback of 4064 RGB
words and 4064 alpha bytes per run, and resource retirement. The first
extended run observed one mismatch; 13 subsequent Termux runs and one
app-UID run passed. Linked modules passed SPIR-V validation, but Vulkan
validation was unavailable. See docs/s23-stability-roadmap.md for the
open stability gate and scope limitations.

### Stability controls (2026-12-10 fork audit)

The independent probe accepts `--clear-only` after the SPIR-V argument.
It performs clear, layout transitions and readback without a dispatch.
The runtime test binary also exposes `split_storage_clear_only_gpu_readback`,
`split_storage_dedicated_gpu_readback` and
`split_storage_dedicated_clear_only_gpu_readback`. The latter two allocate
dedicated images using a test-only allocation choice, not a product policy.

After staging the runtime binary and fixture files as above:

    sh stress-translated.sh ./runtime-test ./stress-logs 24

Alternates baseline and TU_DEBUG=noubwc (test process only) and tests both
translated and no-dispatch controls. Every failure/skip is reported, logs
are retained, and any nonpassing run makes the command exit nonzero.
No driver defaults are modified. See the fork audit for observed results.

### Independent runtime-shaped transfer control

`--runtime-clear` exercises 64 image pairs with optimal tiling and actual
candidate RGB/alpha usage flags (0x1f/0xf), 31/32 widths, clear and
readback, without dispatch. Additional experimental modes each vary
one condition: `--runtime-clear-no-color`, `--runtime-clear-direct`,
`--runtime-clear-symmetric`, `--runtime-clear-rgb-only` (alpha allocated
but unused), `--runtime-clear-reverse-copy`, `--runtime-clear-copy-barrier`,
`--runtime-clear-distant`. A nonzero mismatch count is a failure, not a
tolerance or a retry. The probe prints the actual driver and validation
tool state.

For an isolated driver comparison, stage trusted ICD manifests and
Khronos validation layer with their library paths/dependencies. On
Termux, apt download and dpkg-deb -x can stage packages without installing
or upgrading the existing driver. Verify package hashes against the
signed index, adjust manifests to the extracted library path, and use:

    export VK_LAYER_PATH=/path/to/layer-manifest-directory
    sh stress-driver-clear.sh ./probe write.comp.spv /path/old.json /path/new.json ./driver-logs 8

This script requires the validation tool to be active, requests
synchronization validation, alternates driver order, retains every log
and reports failures. For runtime tests unset METAL2VULKAN_TEST_UNVALIDATED
when a working layer is staged. M2V_TEST_SPLIT_MAP_BEFORE is a diagnostic
mapping-time control, not a product setting. See
docs/s23-xr10-driver-validation.md for results and the remaining
ordered-surface regression blocking a driver upgrade.

### Native compute-encoder regression

The test `split_storage_native_compute_encoder` exercises the runtime's
own compute and blit encoders, including bind-time specialization and
serial read/write/read hazards. In addition to the float and half fixtures,
assemble these from the same public engine fixture directory:

    llvm-as-22 crates/metal2vulkan-validation/fixtures/public/engine/s23_split_storage_overwrite.ll -o s23_split_storage_overwrite.bc
    llvm-as-22 crates/metal2vulkan-validation/fixtures/public/engine/fpv_swizzled_reads.ll -o fpv_swizzled_reads.bc

Stage them alongside the two earlier .bc files and the Android test
executable. Use the validated environment above, then:

    ./runtime-test split_storage_native_compute_encoder --nocapture --test-threads=1

Both float and half cases must report matching RGB words and alpha
bytes, two distinct writes/reads, rebind, refusals and retirement.
The candidate allocation remains internal to tests; this is not a
public capability switch. No UBWC override is needed for this test on
the tested drivers. The original independent transfer instability
on 26.0.6 is not resolved by these results.

### In-place two-plane surface regression

Run the same validated environment and four AIR fixtures as for the
native compute encoder test:

    ./runtime-test split_storage_surface_in_place_compute --nocapture --test-threads=1

Require both float and half cases to report partial/full writes,
sampled read, host update, raw planes and guards passed. The test
qualifies actual linear pitches and image allocation ranges, checks
zero copies and zero live texture/descriptor gauges after retirement.
A SKIPPED result is not a pass of the surface gate. Imports, copied
plane images and actual guest IOSurface memory are not qualified here.

### Copied surface and backing-buffer coherence

With the same four staged AIR fixtures, run both surface modes:

    ./runtime-test split_storage_surface_ --nocapture --test-threads=1

Require two passing tests, with both float and half cases in each
reporting matching raw planes, guards, and GPU alias snapshot and
update. The copied case uses non-native pitches and checks row padding,
writeback before a blit that reads the backing buffer, and reloading
the planes after a GPU buffer write. In-place remains zero-copy.
Do not count a skipped case as a pass. Mixed and imported images
are still outside this qualification.

### Mixed placement regression

The surface filter now runs four tests (both in place, both copied,
RGB copied only, alpha copied only). The nonzero buffer offset and
separate alias buffer must preserve the same bytes and sampled values.
For the fixed 15-dispatch workload the expected copy counts are
0/34/17/17 respectively. No skipped case counts as qualification.
A whole-buffer-span negative control produced 21 instead of 17
copies in both mixed modes. See the roadmap for the intermittent
old and new driver readback failures; successful surface cases do
not independently qualify all GPU transfer paths.

### Explicit private loader and per-image compression diagnosis

For a staged private package, point the runtime test at the actual
loader and a manifest referencing the renamed ICD:

    export M2V_TEST_VULKAN_LOADER="$D/libidroid_vulkan_loader.so"
    export VK_DRIVER_FILES="$D/manifests/icd.json"

The test helper requires an absolute loader path. Stage validation
separately, with its own closed dependency graph. This test is not
an app-UID qualification.

The independent probe now accepts four compression diagnostic modes.
They require the advertised and enabled imageCompressionControl
feature, check the exact requested image format properties and
query the created images' compression properties. On unsupported
devices, exit 77 is a skip. For each of these modes, keep TU_DEBUG
unset and use active validation:

    ./probe write.comp.spv --runtime-clear-compression-default
    ./probe write.comp.spv --runtime-clear-uncompressed-rgb
    ./probe write.comp.spv --runtime-clear-uncompressed-alpha
    ./probe write.comp.spv --runtime-clear-uncompressed-both

Compare all 64 configurations, not only the reported compression flags.
Disabling compression is for diagnostic use, not a production policy.
The staged 26.3.2 result and failures are recorded in the roadmap.

### Shader-free patterned transfer matrix

All clear/transfer-only modes now avoid creating shaders and pipelines.
The new modes use changing exact colors and poison the readback
before every submission. Run the entire matrix (including two
readback paths from the same image) with a selected trusted ICD:

    VK_DRIVER_FILES=/path/to/icd.json VK_LAYER_PATH=/path/to/layers \
      gpu/tests/split-storage/stress-pattern-transfer.sh ./probe ./pattern-logs 6

No SPIR-V module is required for these modes. The runner requests
validation, keeps every log and returns nonzero on any failed or
skipped mode. Single-plane and linear-readback passes are not a
driver qualification: both also failed on 26.3.2 in the final
matrix. RGB-only disabled compression is diagnostic, not a
production setting. See the roadmap for the final interleaved A/B.

### Host page bridge qualification

The reims-vgpu patch contains
xr10_surface_over_host_pages_merges_both_planes_on_vulkan. Build its
ARM64 release unit-test binary with the normal GPU environment:

    cd work/src/reims-vgpu
    cargo test --release --target aarch64-linux-android -j 2 \
      -p reims-vgpu-vulkan --lib --no-run

Run the named test with IDROID_VULKAN_LOADER pointing to a trusted
absolute private loader and VK_DRIVER_FILES to its ICD manifest.
Enable the separately staged validation layer and the existing
uncalibrated GPU compatibility option. Require the actual writable
copy fallback (a native pointer import skips this case), all byte
comparisons, the deallocator, and no validation errors in the log.
This test exercises render and readback through real reims-vgpu
host-page import and completion machinery, not a guest compute
dispatch. The runtime regression
linear_alignment_queries_depth_and_stencil_aspects also checks
the startup alignment queries.

### Paired storage read_write (translator qualification)

The two new authored AIR fixtures read RGB and alpha from the same
static storage slot, transform the four values, and write both
planes. The runtime binding gate is unchanged. For the raw hardware
test, assemble the two public engine fixtures to bitcode with the
same stem, then use the existing explicit loader/ICD/validation
environment and M2V_TEST_SPLIT_AIR_DIR:

    ./runtime-test translated_split_storage_read_write_gpu --nocapture --test-threads=1

The test covers float/half, asymmetric image extents and nil;
eight actual dispatch configurations are required, not a skip.
M2V_TEST_SPLIT_SPIRV_DIR optionally retains the two linked modules.
The CPU interpreter test split_xr_storage_read_write_matches_reference_and_guards
covers the entire RGB and alpha code domains. Intermittent RGB
corruption remains on both tested Turnip versions, as documented
in the roadmap. This is not a qualification of render-target,
heap or live guest read_write.

### Native read_write specialization

The experimental runtime dispatch switch is
M2V_ENABLE_XR10_READ_WRITE=1. It is not enabled by the Android
application. With M2V_ENABLE_XR10_PRIVATE_STORAGE=1, this regression
also exercises the public standalone Private allocation API:

    ./runtime-test split_storage_native_read_write_encoder --nocapture --test-threads=1

Stage the two read_write fixtures and the existing float initializer
and fpv_swizzled_reads bitcode as for the other native tests.
Require actual float and half cases, two serial read/modify/write
operations, exact RGB, alpha and ordinary-image comparisons, and
zero retired resource gauges. Without the RW switch the test instead
requires the storage refusal. The precompiled ordinary variant must
remain refused even when the switch is set. This test does not
qualify Shared read_write, render-target or heap read_write.

### Renderable Private read_write

With M2V_ENABLE_XR10_READ_WRITE=1 and
M2V_ENABLE_XR10_RENDER_STORAGE=1, run:

    ./runtime-test split_storage_render_read_write_transitions --nocapture --test-threads=1

Stage the existing read_write float/half and fpv_swizzled_reads
fixtures plus rt6_samples.bc and exf_fetch_blend.bc (assembled
from the public engine AIR). Require four actual cases with
five snapshots each, both guest BlockWritesOnly and explicit
ShaderWrite usages, no validation errors and resource retirement.
With the render allocation gate off the public path remains
ordinary and the test uses its internal paired allocation.
This regression qualifies dynamic ordered local reads and
standalone optimal images only, not heap aliasing or the
legacy sampled attachment-feedback path.

### Placed Private renderable heap read_write

Use M2V_ENABLE_XR10_READ_WRITE=1 and M2V_ENABLE_XR10_HEAP_STORAGE=1
with the same AIR fixtures and validation environment as the
standalone renderable regression:

    ./runtime-test split_storage_heap_read_write_transitions --nocapture --test-threads=1

Require actual heap allocation at all three logged extents and
four executed 8x8 cases, eleven snapshots per case, six physical
alias moves, unchanged neighbour, alpha-only alias tracking and
resource retirement. Off switch skips the new heap execution.
The standalone render allocation switch is independent.
