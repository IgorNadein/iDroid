// SPDX-License-Identifier: GPL-3.0-or-later

// Independent split XR10 compute-write test. No guest data or Metal binaries.
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#define VK(expr)                                       \
  do {                                                 \
    VkResult r = (expr);                               \
    if (r != VK_SUCCESS) {                             \
      std::fprintf(stderr, "%s: %d\n", #expr, int(r)); \
      std::exit(1);                                    \
    }                                                  \
  } while (0)
template <class T>
T init(VkStructureType type) {
  T out{};
  out.sType = type;
  return out;
}
constexpr uint32_t W = 32, H = 16, N = W * H;
VkPhysicalDevice gpu;
VkDevice dev;
// Diagnostic only: ask Vulkan to disable compression for selected images,
// never change the process-wide driver settings.
unsigned compression_mask = 0;
PFN_vkGetImageSubresourceLayout2EXT compression_layout = nullptr;
unsigned compression_counts[2][2]{};
unsigned compression_mismatches = 0;
uint32_t memory_type(uint32_t bits, VkMemoryPropertyFlags flags) {
  VkPhysicalDeviceMemoryProperties p;
  vkGetPhysicalDeviceMemoryProperties(gpu, &p);
  for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
    if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & flags) == flags) return i;
  std::fprintf(stderr, "no suitable memory type\n");
  std::exit(1);
}
struct Image {
  VkImage image;
  VkDeviceMemory memory;
  VkImageView view;
};
constexpr VkFormat formats[2] = {VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_FORMAT_R8_UNORM};
constexpr VkImageUsageFlags base = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
bool uncompressed(VkFormat format) {
  return (compression_mask & (format == formats[0] ? 1u : 2u)) != 0;
}
bool supports(VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage) {
  auto p3 = init<VkFormatProperties3>(VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3);
  auto p2 = init<VkFormatProperties2>(VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2);
  p2.pNext = &p3;
  vkGetPhysicalDeviceFormatProperties2(gpu, format, &p2);
  auto bits = tiling == VK_IMAGE_TILING_LINEAR ? p3.linearTilingFeatures : p3.optimalTilingFeatures;
  auto required =
      VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_2_STORAGE_WRITE_WITHOUT_FORMAT_BIT;
  if ((bits & required) != required) return false;
  auto info = init<VkPhysicalDeviceImageFormatInfo2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2);
  info.format = format;
  info.type = VK_IMAGE_TYPE_2D;
  info.tiling = tiling;
  info.usage = usage;
  auto control = init<VkImageCompressionControlEXT>(VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_CONTROL_EXT);
  control.flags = VK_IMAGE_COMPRESSION_DISABLED_EXT;
  if (uncompressed(format)) info.pNext = &control;
  auto result = init<VkImageFormatProperties2>(VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2);
  if (vkGetPhysicalDeviceImageFormatProperties2(gpu, &info, &result) != VK_SUCCESS) return false;
  const auto& p = result.imageFormatProperties;
  return p.maxExtent.width >= W && p.maxExtent.height >= H && (p.sampleCounts & VK_SAMPLE_COUNT_1_BIT);
}
Image make_image(VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage, uint32_t width = W) {
  auto ci = init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
  ci.imageType = VK_IMAGE_TYPE_2D;
  ci.format = format;
  ci.extent = {width, H, 1};
  ci.mipLevels = ci.arrayLayers = 1;
  ci.samples = VK_SAMPLE_COUNT_1_BIT;
  ci.tiling = tiling;
  ci.usage = usage;
  ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  auto control = init<VkImageCompressionControlEXT>(VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_CONTROL_EXT);
  control.flags = VK_IMAGE_COMPRESSION_DISABLED_EXT;
  if (uncompressed(format)) ci.pNext = &control;
  Image im{};
  VK(vkCreateImage(dev, &ci, nullptr, &im.image));
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(dev, im.image, &req);
  auto ai = init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  VK(vkAllocateMemory(dev, &ai, nullptr, &im.memory));
  VK(vkBindImageMemory(dev, im.image, im.memory, 0));
  if (compression_layout) {
    auto sub = init<VkImageSubresource2EXT>(VK_STRUCTURE_TYPE_IMAGE_SUBRESOURCE_2_EXT);
    sub.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0};
    auto props = init<VkImageCompressionPropertiesEXT>(VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_PROPERTIES_EXT);
    auto layout = init<VkSubresourceLayout2EXT>(VK_STRUCTURE_TYPE_SUBRESOURCE_LAYOUT_2_EXT);
    layout.pNext = &props;
    compression_layout(dev, im.image, &sub, &layout);
    const bool disabled = props.imageCompressionFlags == VK_IMAGE_COMPRESSION_DISABLED_EXT;
    ++compression_counts[format == formats[0] ? 0 : 1][disabled ? 1 : 0];
    if (uncompressed(format) && !disabled) {
      std::fprintf(stderr, "compression disabled request not reflected by image properties: format %d flags %#x\n",
                   int(format), unsigned(props.imageCompressionFlags));
      ++compression_mismatches;
    }
  }
  auto vi = init<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
  vi.image = im.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = format;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VK(vkCreateImageView(dev, &vi, nullptr, &im.view));
  return im;
}
int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) return 2;
  const char* mode = argc == 3 ? argv[2] : "";
  const bool no_color = std::strcmp(mode, "--runtime-clear-no-color") == 0;
  const bool direct = std::strcmp(mode, "--runtime-clear-direct") == 0;
  const bool symmetric = std::strcmp(mode, "--runtime-clear-symmetric") == 0;
  const bool rgb_only = std::strcmp(mode, "--runtime-clear-rgb-only") == 0;
  const bool reverse_copy = std::strcmp(mode, "--runtime-clear-reverse-copy") == 0;
  const bool copy_barrier = std::strcmp(mode, "--runtime-clear-copy-barrier") == 0;
  const bool distant = std::strcmp(mode, "--runtime-clear-distant") == 0;
  const bool compression_default = std::strcmp(mode, "--runtime-clear-compression-default") == 0;
  if (std::strcmp(mode, "--runtime-clear-uncompressed-rgb") == 0) compression_mask = 1;
  if (std::strcmp(mode, "--runtime-clear-uncompressed-alpha") == 0) compression_mask = 2;
  if (std::strcmp(mode, "--runtime-clear-uncompressed-both") == 0) compression_mask = 3;
  const bool compression_probe = compression_default || compression_mask != 0;
  const bool runtime_clear = std::strcmp(mode, "--runtime-clear") == 0 ||
                             no_color || direct || symmetric || rgb_only || reverse_copy || copy_barrier || distant || compression_probe;
  const bool clear_only = runtime_clear || std::strcmp(mode, "--clear-only") == 0;
  if (argc == 3 && !clear_only) return 2;
  auto app = init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
  app.apiVersion = VK_API_VERSION_1_3;
  auto ic = init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
  ic.pApplicationInfo = &app;
  VkInstance inst;
  VK(vkCreateInstance(&ic, nullptr, &inst));
  uint32_t n = 0;
  VK(vkEnumeratePhysicalDevices(inst, &n, nullptr));
  if (n != 1) {
    std::fprintf(stderr, "select one ICD\n");
    return 2;
  }
  VK(vkEnumeratePhysicalDevices(inst, &n, &gpu));
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(gpu, &props);
  std::printf("GPU: %s\n", props.deviceName);
  if (props.apiVersion >= VK_API_VERSION_1_3) {
    auto driver = init<VkPhysicalDeviceDriverProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES);
    auto p2 = init<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
    p2.pNext = &driver;
    vkGetPhysicalDeviceProperties2(gpu, &p2);
    std::printf("Driver: %s (%s)\n", driver.driverName, driver.driverInfo);
    uint32_t tool_count = 0;
    VK(vkGetPhysicalDeviceToolProperties(gpu, &tool_count, nullptr));
    std::vector<VkPhysicalDeviceToolProperties> tools(
        tool_count, init<VkPhysicalDeviceToolProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TOOL_PROPERTIES));
    if (tool_count) VK(vkGetPhysicalDeviceToolProperties(gpu, &tool_count, tools.data()));
    bool validated = false;
    for (const auto& tool : tools)
      validated |= (tool.purposes & VK_TOOL_PURPOSE_VALIDATION_BIT) != 0;
    std::printf("Validation tool: %s\n", validated ? "active" : "not active");
  }
  VkPhysicalDeviceFeatures available;
  vkGetPhysicalDeviceFeatures(gpu, &available);
  if (props.apiVersion < VK_API_VERSION_1_3 || !available.shaderStorageImageWriteWithoutFormat) return 77;
  uint32_t qn = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qn, nullptr);
  std::vector<VkQueueFamilyProperties> qp(qn);
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qn, qp.data());
  uint32_t qi = 0;
  while (qi < qn && !(qp[qi].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++qi;
  if (qi == qn) return 77;
  float priority = 1;
  auto qci = init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
  qci.queueFamilyIndex = qi;
  qci.queueCount = 1;
  qci.pQueuePriorities = &priority;
  VkPhysicalDeviceFeatures enabled{};
  enabled.shaderStorageImageWriteWithoutFormat = VK_TRUE;
  auto dc = init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
  dc.queueCreateInfoCount = 1;
  dc.pQueueCreateInfos = &qci;
  dc.pEnabledFeatures = &enabled;
  auto compression = init<VkPhysicalDeviceImageCompressionControlFeaturesEXT>(
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_COMPRESSION_CONTROL_FEATURES_EXT);
  const char* ext = VK_EXT_IMAGE_COMPRESSION_CONTROL_EXTENSION_NAME;
  if (compression_probe) {
    uint32_t count = 0;
    VK(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr));
    std::vector<VkExtensionProperties> exts(count);
    VK(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, exts.data()));
    auto features = init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    features.pNext = &compression;
    vkGetPhysicalDeviceFeatures2(gpu, &features);
    if (!compression.imageCompressionControl ||
        std::none_of(exts.begin(), exts.end(), [&](const auto& p) { return std::strcmp(p.extensionName, ext) == 0; })) {
      std::puts("SKIPPED: image compression control unavailable");
      vkDestroyInstance(inst, nullptr);
      return 77;
    }
    dc.pNext = &compression;
    dc.enabledExtensionCount = 1;
    dc.ppEnabledExtensionNames = &ext;
  }
  VK(vkCreateDevice(gpu, &dc, nullptr, &dev));
  if (compression_probe) {
    compression_layout = reinterpret_cast<PFN_vkGetImageSubresourceLayout2EXT>(
        vkGetDeviceProcAddr(dev, "vkGetImageSubresourceLayout2EXT"));
    if (!compression_layout) {
      vkDestroyDevice(dev, nullptr);
      vkDestroyInstance(inst, nullptr);
      return 1;
    }
    std::printf("Compression control: RGB disable=%u alpha disable=%u\n",
                unsigned((compression_mask & 1) != 0), unsigned((compression_mask & 2) != 0));
  }
  VkQueue queue;
  vkGetDeviceQueue(dev, qi, 0, &queue);
  std::ifstream f(argv[1], std::ios::binary | std::ios::ate);
  auto size = f.tellg();
  if (size <= 0 || size % 4) return 2;
  std::vector<uint32_t> words(static_cast<size_t>(size) / 4);
  f.seekg(0);
  f.read(reinterpret_cast<char*>(words.data()), size);
  if (!f) return 2;
  auto sc = init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
  sc.codeSize = words.size() * 4;
  sc.pCode = words.data();
  VkShaderModule shader;
  VK(vkCreateShaderModule(dev, &sc, nullptr, &shader));
  VkDescriptorSetLayoutBinding bindings[2]{};
  for (unsigned i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  auto dl = init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
  dl.bindingCount = 2;
  dl.pBindings = bindings;
  VkDescriptorSetLayout layout;
  VK(vkCreateDescriptorSetLayout(dev, &dl, nullptr, &layout));
  auto pl = init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
  pl.setLayoutCount = 1;
  pl.pSetLayouts = &layout;
  VkPipelineLayout pipeline_layout;
  VK(vkCreatePipelineLayout(dev, &pl, nullptr, &pipeline_layout));
  auto ci = init<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
  ci.layout = pipeline_layout;
  ci.stage = init<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
  ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  ci.stage.module = shader;
  ci.stage.pName = "main";
  VkPipeline pipeline;
  VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline));
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2};
  auto pc = init<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
  pc.maxSets = 1;
  pc.poolSizeCount = 1;
  pc.pPoolSizes = &ps;
  VkDescriptorPool pool;
  VK(vkCreateDescriptorPool(dev, &pc, nullptr, &pool));
  auto da = init<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
  da.descriptorPool = pool;
  da.descriptorSetCount = 1;
  da.pSetLayouts = &layout;
  VkDescriptorSet set;
  VK(vkAllocateDescriptorSets(dev, &da, &set));
  auto bc = init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
  const VkDeviceSize alpha_offset = distant ? 65536 : 4 * N;
  bc.size = alpha_offset + N;
  bc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  VkBuffer buffer;
  VK(vkCreateBuffer(dev, &bc, nullptr, &buffer));
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(dev, buffer, &req);
  auto ma = init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
  ma.allocationSize = req.size;
  ma.memoryTypeIndex = memory_type(
      req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkDeviceMemory memory;
  VK(vkAllocateMemory(dev, &ma, nullptr, &memory));
  VK(vkBindBufferMemory(dev, buffer, memory, 0));
  void* mapped;
  VK(vkMapMemory(dev, memory, 0, VK_WHOLE_SIZE, 0, &mapped));
  auto cp = init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
  cp.queueFamilyIndex = qi;
  cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  VkCommandPool commands;
  VK(vkCreateCommandPool(dev, &cp, nullptr, &commands));
  auto ca = init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
  ca.commandPool = commands;
  ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  ca.commandBufferCount = 1;
  VkCommandBuffer cmd;
  VK(vkAllocateCommandBuffers(dev, &ca, &cmd));
  unsigned tested = 0, bad = 0;
  for (auto tiling : {VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_TILING_LINEAR}) {
    if (runtime_clear && tiling != VK_IMAGE_TILING_OPTIMAL) continue;
    for (auto usage :
         {base, base | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT}) {
      if (runtime_clear && usage != base) continue;
      const auto rgb_usage = runtime_clear && !no_color ? base | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : usage;
      const auto alpha_usage = symmetric ? rgb_usage : runtime_clear ? base : usage;
      bool support[2] = {supports(formats[0], tiling, rgb_usage), supports(formats[1], tiling, alpha_usage)};
      std::printf("%s %s: RGB storage %s; alpha storage %s (usage %#x/%#x)\n",
                  tiling == VK_IMAGE_TILING_OPTIMAL ? "optimal" : "linear",
                  usage == base ? "compute" : "compute+render", support[0] ? "yes" : "no",
                  support[1] ? "yes" : "no", unsigned(rgb_usage), unsigned(alpha_usage));
      if (!support[0] || !support[1]) continue;
      for (unsigned iteration = 0; iteration < (runtime_clear ? 64u : 1u); ++iteration) {
        const uint32_t rw = runtime_clear && iteration % 4 == 2 ? W - 1 : W;
        const uint32_t aw = runtime_clear && iteration % 4 == 1 ? W - 1 : W;
        Image images[2] = {make_image(formats[0], tiling, rgb_usage, rw), make_image(formats[1], tiling, alpha_usage, aw)};
        const uint32_t image_count = rgb_only ? 1 : 2;
        VkDescriptorImageInfo infos[2]{};
        VkWriteDescriptorSet writes[2]{};
        for (unsigned i = 0; i < 2; ++i) {
          infos[i].imageView = images[i].view;
          infos[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
          writes[i] = init<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
          writes[i].dstSet = set;
          writes[i].dstBinding = i;
          writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
          writes[i].descriptorCount = 1;
          writes[i].pImageInfo = &infos[i];
        }
        if (!clear_only) vkUpdateDescriptorSets(dev, 2, writes, 0, nullptr);
        VK(vkResetCommandBuffer(cmd, 0));
        auto begin = init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        VK(vkBeginCommandBuffer(cmd, &begin));
        VkImageMemoryBarrier barriers[2]{};
        for (unsigned i = 0; i < 2; ++i) {
          auto& b = barriers[i];
          b = init<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
          b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
          b.newLayout = clear_only ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL;
          b.dstAccessMask = clear_only ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_SHADER_WRITE_BIT;
          b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
          b.image = images[i].image;
          b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        }
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             clear_only ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0, 0, nullptr, 0, nullptr, image_count, barriers);
        if (clear_only) {
          VkClearColorValue white{};
          for (auto& f : white.float32) f = 1.f;
          for (uint32_t i = 0; i < image_count; ++i)
            vkCmdClearColorImage(cmd, barriers[i].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &white, 1, &barriers[i].subresourceRange);
          if (!direct) {
            for (auto& b : barriers) {
              b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
              b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
              b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
              b.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            }
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 0, 0, nullptr, 0, nullptr, image_count, barriers);
          }
        } else {
          vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
          vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout, 0, 1, &set, 0, nullptr);
          vkCmdDispatch(cmd, W / 8, H / 8, 1);
        }
        for (auto& b : barriers) {
          b.oldLayout = direct ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL;
          b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
          b.srcAccessMask = clear_only ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_SHADER_WRITE_BIT;
          b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        }
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, image_count, barriers);
        for (unsigned k = 0; k < image_count; ++k) {
          const unsigned i = reverse_copy ? image_count - 1 - k : k;
          if (copy_barrier && k) {
            auto order = init<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
            order.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            order.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0, 1, &order, 0, nullptr, 0, nullptr);
          }
          VkBufferImageCopy copy{};
          copy.bufferOffset = i ? alpha_offset : 0;
          copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
          copy.imageExtent = {i ? aw : rw, H, 1};
          vkCmdCopyImageToBuffer(cmd, images[i].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
        }
        auto host = init<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0,
                             nullptr, 0, nullptr);
        VK(vkEndCommandBuffer(cmd));
        auto submit = init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        VK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VK(vkQueueWaitIdle(queue));
        auto* rgb = static_cast<uint32_t*>(mapped);
        auto* alpha = static_cast<uint8_t*>(mapped) + alpha_offset;
        for (unsigned i = 0; i < N; ++i) {
          auto code = [](float v) {
            return unsigned(std::clamp(std::nearbyint(v * 510.f + 384.f), 0.f, 1023.f));
          };
          auto v = [](int k) { return float(k) / 128.f; };
          unsigned expected = (code(v(int(i % 257) - 128)) << 20) | (code(v(int((i * 3) % 257) - 128)) << 10) |
                              code(v(int((i * 7) % 257) - 128));
          unsigned a = unsigned(std::clamp(std::nearbyint(v(int(i % 193) - 32) * 255.f), 0.f, 255.f));
          if (clear_only) { expected = UINT32_MAX; a = 255; }
          const bool bad_rgb = i < rw * H && rgb[i] != expected;
          const bool bad_alpha = !rgb_only && i < aw * H && alpha[i] != a;
          if (bad_rgb || bad_alpha) {
            if (bad < 5) std::printf("mismatch iteration %u pixel %u RGB=%u alpha=%u\n", iteration, i, bad_rgb, bad_alpha);
            ++bad;
          }
        }
        ++tested;
        for (auto im : images) {
          vkDestroyImageView(dev, im.view, nullptr);
          vkDestroyImage(dev, im.image, nullptr);
          vkFreeMemory(dev, im.memory, nullptr);
        }
      }
    }
  }
  if (compression_probe)
    std::printf("Image compression properties: RGB default/other=%u disabled=%u; alpha default/other=%u disabled=%u\n",
                compression_counts[0][0], compression_counts[0][1], compression_counts[1][0], compression_counts[1][1]);
  std::printf("Split storage %s: %u configurations, %u pixels, %u mismatches\n", runtime_clear ? mode + 2 : clear_only ? "clear-only" : "compute", tested, tested * N, bad);
  vkUnmapMemory(dev, memory);
  vkDestroyCommandPool(dev, commands, nullptr);
  vkDestroyBuffer(dev, buffer, nullptr);
  vkFreeMemory(dev, memory, nullptr);
  vkDestroyDescriptorPool(dev, pool, nullptr);
  vkDestroyPipeline(dev, pipeline, nullptr);
  vkDestroyPipelineLayout(dev, pipeline_layout, nullptr);
  vkDestroyDescriptorSetLayout(dev, layout, nullptr);
  vkDestroyShaderModule(dev, shader, nullptr);
  vkDestroyDevice(dev, nullptr);
  vkDestroyInstance(inst, nullptr);
  return tested ? (bad || compression_mismatches ? 1 : 0) : 77;
}
