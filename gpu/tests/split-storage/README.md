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
