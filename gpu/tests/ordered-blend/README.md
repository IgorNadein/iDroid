# Ordered split-plane XR10 blending probe

Independent, original GLSL and Vulkan C++ fixture, with no Apple shader code.
This probes the capability required for the iOS compositor's refused
RGB10A82PXR10 destination-over pipeline. It does **not** implement that
pipeline in metal2vulkan or alter any installed APK.

The probe creates two optimal-tiled images (A2R10G10B10_UNORM_PACK32 and
R8_UNORM). Both are simultaneously color and input attachments in a
render pass. It enables VK_EXT_rasterization_order_attachment_access
and the color-access flags on both the subpass and pipeline, so overlapping
fragments can observe previous writes in rasterization order. Without that
extension the test exits 77, not success. No dual-source blend is used.

A shader reads both prior planes, applies destination-over with alternating
positive and negative XR source colors, and writes both outputs. In code
space the bias cancels for this particular blend: RGB code = previous
code + source value * (1 - destination alpha) * 510. Explicit nearest-even
quantization and a small interior offset avoid repeatedly losing a code
through the driver's UNORM conversion. The unused two color-plane bits
are checked to remain zero. The CPU reference quantizes between layers,
as the encoded image does. It is not a measured Metal half-tile reference.

## Build and run

On a machine with the Android NDK:
```sh
ANDROID_NDK=/path/to/ndk OUT=/path/to/output ./build.sh native
```
On a machine with glslangValidator:
```sh
OUT=/path/to/output ./build.sh shaders
```
Copy the executable and both SPIR-V files into a private directory on the
phone. With the Termux generic Vulkan loader and Turnip ICD installed:
```sh
LD_LIBRARY_PATH="$PREFIX/lib" \
VK_DRIVER_FILES="$PREFIX/share/vulkan/icd.d/freedreno_icd.aarch64.json" \
./ordered-blend-probe ordered.vert.spv ordered.frag.spv
```
Use a single ICD, not a combination of the system driver and software
Vulkan. For the existing private app-local Turnip test environment, replace
the executable's DT_NEEDED libvulkan.so with libidroid_vulkan_loader.so
using patchelf, copy it and the shader files into the app's private
diagnostic directory, then run with run-as and the private loader/ICD.
This needs a debuggable APK; no root or guest filesystem modifications.

## Result on S23 Ultra (2026-12-10)

Mesa Turnip 26.0.6: maxFragmentDualSrcAttachments=1,
maxColorAttachments=8, attachmentFeedbackLoopLayout=true,
rasterizationOrderColorAttachmentAccess=true.

32 cases (four initial alpha codes, 1/2/4/8 overlapping layers, instanced
and separate-draw paths), 8192 pixels per run. Both Termux and app UID
with the private loader returned zero RGB/alpha code error and zero
mismatches. The test allows one code of precision variation; it rejects
any larger difference or nonzero padding bits.

Initial unquantized output accumulated up to 7 RGB codes of error across
8 layers. Explicit code quantization resolved it in these fixtures.

## Integration boundary

The current runtime's feedback loop uses sampled images and barriers
between draws, which do not guarantee ordering inside a draw. Its
alternative input-attachment path is currently selected on devices
without feedback-loop support; the split alpha plane is not exposed
as an own input there. The extension must be enabled in the actual
runtime's device creation and supported through render-pass selection,
pipeline keys, descriptor binding, split-plane input references and
shader lowering. Where the required capability or image usage is absent,
keep the explicit refusal; do not silently substitute alpha=1 or skip
writes. Test the actual IOSurface formats, attachment holes, write masks,
depth/stencil, and ordering against existing runtime fixtures.

References:
- https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_rasterization_order_attachment_access.html
- https://github.com/KhronosGroup/Vulkan-Samples/tree/main/samples/extensions/rasterization_order_attachment_access
