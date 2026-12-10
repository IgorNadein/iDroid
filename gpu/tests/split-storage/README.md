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
