// SPDX-License-Identifier: GPL-3.0-or-later

// Isolated Vulkan experiment: ordered programmable blending of a split XR10
// target. No guest firmware, app data, display, or Metal artifacts required.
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

#define VKCHECK(expr)                             \
  do {                                            \
    VkResult r = (expr);                          \
    if (r != VK_SUCCESS) {                        \
      std::fprintf(stderr, "%s: %d\n", #expr, r); \
      std::exit(1);                               \
    }                                             \
  } while (0)
template <class T>
T init(VkStructureType type) {
  T out{};
  out.sType = type;
  return out;
}
constexpr uint32_t W = 16, H = 16, N = W * H;
struct Image {
  VkImage image;
  VkDeviceMemory memory;
  VkImageView view;
};
VkDevice dev;
VkPhysicalDevice gpu;
uint32_t memory_type(uint32_t bits, VkMemoryPropertyFlags flags) {
  VkPhysicalDeviceMemoryProperties p;
  vkGetPhysicalDeviceMemoryProperties(gpu, &p);
  for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
    if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & flags) == flags) return i;
  std::fprintf(stderr, "no suitable memory type\n");
  std::exit(1);
}
VkShaderModule shader(const char* path) {
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  auto n = f.tellg();
  if (n <= 0 || n % 4) std::exit(1);
  std::vector<uint32_t> words(static_cast<size_t>(n) / 4);
  f.seekg(0);
  f.read(reinterpret_cast<char*>(words.data()), n);
  if (!f) std::exit(1);
  auto ci = init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
  ci.codeSize = words.size() * 4;
  ci.pCode = words.data();
  VkShaderModule m;
  VKCHECK(vkCreateShaderModule(dev, &ci, nullptr, &m));
  return m;
}
Image image(VkFormat format) {
  auto ci = init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
  ci.imageType = VK_IMAGE_TYPE_2D;
  ci.format = format;
  ci.extent = {W, H, 1};
  ci.mipLevels = ci.arrayLayers = 1;
  ci.samples = VK_SAMPLE_COUNT_1_BIT;
  ci.tiling = VK_IMAGE_TILING_OPTIMAL;
  ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
             VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  Image im{};
  VKCHECK(vkCreateImage(dev, &ci, nullptr, &im.image));
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(dev, im.image, &req);
  auto ai = init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  VKCHECK(vkAllocateMemory(dev, &ai, nullptr, &im.memory));
  VKCHECK(vkBindImageMemory(dev, im.image, im.memory, 0));
  auto vi = init<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
  vi.image = im.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = format;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VKCHECK(vkCreateImageView(dev, &vi, nullptr, &im.view));
  return im;
}
int main(int argc, char** argv) {
  bool translated = false, dynamic = false;
  if (argc < 3) return 2;
  for (int i = 3; i < argc; ++i) {
    if (std::strcmp(argv[i], "--translated") == 0)
      translated = true;
    else if (std::strcmp(argv[i], "--dynamic") == 0)
      dynamic = true;
    else
      return 2;
  }
#if !defined(VK_KHR_dynamic_rendering_local_read)
  if (dynamic) {
    std::fprintf(stderr, "Build with Vulkan headers supporting dynamic rendering local read\n");
    return 77;
  }
#endif
  auto app = init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
  app.apiVersion = dynamic ? VK_API_VERSION_1_3 : VK_API_VERSION_1_2;
  auto ic = init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
  ic.pApplicationInfo = &app;
  VkInstance inst;
  VKCHECK(vkCreateInstance(&ic, nullptr, &inst));
  uint32_t n = 0;
  VKCHECK(vkEnumeratePhysicalDevices(inst, &n, nullptr));
  std::vector<VkPhysicalDevice> devices(n);
  VKCHECK(vkEnumeratePhysicalDevices(inst, &n, devices.data()));
  if (n != 1) {
    std::fprintf(stderr, "select one ICD first\n");
    return 2;
  }
  gpu = devices[0];
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(gpu, &props);
  std::printf("GPU: %s; backend: %s\n", props.deviceName, dynamic ? "dynamic local read" : "render pass");
  uint32_t en = 0;
  VKCHECK(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &en, nullptr));
  std::vector<VkExtensionProperties> exts(en);
  VKCHECK(vkEnumerateDeviceExtensionProperties(gpu, nullptr, &en, exts.data()));
  const char* extension = VK_EXT_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_EXTENSION_NAME;
  if (std::none_of(exts.begin(), exts.end(),
                   [&](auto& x) { return std::strcmp(x.extensionName, extension) == 0; })) {
    std::fprintf(stderr, "ordered color access extension unavailable\n");
    return 77;
  }
  auto ordered = init<VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT>(
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT);
  auto features = init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
  features.pNext = &ordered;
  std::vector<const char*> enabled{extension};
#if defined(VK_KHR_dynamic_rendering_local_read)
  auto local = init<VkPhysicalDeviceDynamicRenderingLocalReadFeaturesKHR>(
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES_KHR);
  auto rendering = init<VkPhysicalDeviceDynamicRenderingFeatures>(
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES);
  if (dynamic) {
    const char* name = VK_KHR_DYNAMIC_RENDERING_LOCAL_READ_EXTENSION_NAME;
    if (props.apiVersion < VK_API_VERSION_1_3 ||
        std::none_of(
            exts.begin(), exts.end(), [&](auto& x) { return std::strcmp(x.extensionName, name) == 0; })) {
      std::fprintf(stderr, "dynamic local read unavailable\n");
      return 77;
    }
    enabled.push_back(name);
    ordered.pNext = &local;
    local.pNext = &rendering;
  }
#endif
  vkGetPhysicalDeviceFeatures2(gpu, &features);
#if defined(VK_KHR_dynamic_rendering_local_read)
  if (dynamic && (!local.dynamicRenderingLocalRead || !rendering.dynamicRendering)) {
    std::fprintf(stderr, "dynamic local read feature unavailable\n");
    return 77;
  }
#endif
  if (!ordered.rasterizationOrderColorAttachmentAccess) {
    std::fprintf(stderr, "ordered color access feature unavailable\n");
    return 77;
  }
  ordered.rasterizationOrderDepthAttachmentAccess = ordered.rasterizationOrderStencilAttachmentAccess =
      VK_FALSE;
  uint32_t qn = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qn, nullptr);
  std::vector<VkQueueFamilyProperties> qp(qn);
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qn, qp.data());
  uint32_t qi = 0;
  while (qi < qn && !(qp[qi].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++qi;
  if (qi == qn) return 2;
  float priority = 1;
  auto qci = init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
  qci.queueFamilyIndex = qi;
  qci.queueCount = 1;
  qci.pQueuePriorities = &priority;
  auto dc = init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
  dc.pNext = &ordered;
  dc.queueCreateInfoCount = 1;
  dc.pQueueCreateInfos = &qci;
  dc.enabledExtensionCount = enabled.size();
  dc.ppEnabledExtensionNames = enabled.data();
  VKCHECK(vkCreateDevice(gpu, &dc, nullptr, &dev));
  VkQueue queue;
  vkGetDeviceQueue(dev, qi, 0, &queue);
  std::array<VkFormat, 2> formats{VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_FORMAT_R8_UNORM};
  std::array<Image, 2> images{image(formats[0]), image(formats[1])};
  VkAttachmentDescription ad[2]{};
  VkAttachmentReference refs[2]{};
  VkImageView views[2];
  for (int i = 0; i < 2; ++i) {
    ad[i].format = formats[i];
    ad[i].samples = VK_SAMPLE_COUNT_1_BIT;
    ad[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    ad[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ad[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    ad[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    ad[i].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    ad[i].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    refs[i] = {static_cast<uint32_t>(i), VK_IMAGE_LAYOUT_GENERAL};
    views[i] = images[i].view;
  }
  VkSubpassDescription sub{};
  sub.flags = VK_SUBPASS_DESCRIPTION_RASTERIZATION_ORDER_ATTACHMENT_COLOR_ACCESS_BIT_EXT;
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.inputAttachmentCount = sub.colorAttachmentCount = 2;
  sub.pInputAttachments = sub.pColorAttachments = refs;
  VkSubpassDependency dependency{};
  dependency.srcSubpass = 0;
  dependency.dstSubpass = VK_SUBPASS_EXTERNAL;
  dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependency.dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
  dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dependency.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  auto rpci = init<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
  rpci.attachmentCount = 2;
  rpci.pAttachments = ad;
  rpci.subpassCount = 1;
  rpci.pSubpasses = &sub;
  rpci.dependencyCount = 1;
  rpci.pDependencies = &dependency;
  VkRenderPass rp = VK_NULL_HANDLE;
  if (!dynamic) VKCHECK(vkCreateRenderPass(dev, &rpci, nullptr, &rp));
  auto fci = init<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);
  fci.renderPass = rp;
  fci.attachmentCount = 2;
  fci.pAttachments = views;
  fci.width = W;
  fci.height = H;
  fci.layers = 1;
  VkFramebuffer fb = VK_NULL_HANDLE;
  if (!dynamic) VKCHECK(vkCreateFramebuffer(dev, &fci, nullptr, &fb));
  VkDescriptorSetLayoutBinding bindings[2]{};
  for (uint32_t i = 0; i < 2; ++i)
    bindings[i] = {i, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
  auto dslci = init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
  dslci.bindingCount = 2;
  dslci.pBindings = bindings;
  VkDescriptorSetLayout dsl;
  VKCHECK(vkCreateDescriptorSetLayout(dev, &dslci, nullptr, &dsl));
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 2};
  auto dpci = init<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
  dpci.maxSets = 1;
  dpci.poolSizeCount = 1;
  dpci.pPoolSizes = &ps;
  VkDescriptorPool pool;
  VKCHECK(vkCreateDescriptorPool(dev, &dpci, nullptr, &pool));
  auto dai = init<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
  dai.descriptorPool = pool;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &dsl;
  VkDescriptorSet set;
  VKCHECK(vkAllocateDescriptorSets(dev, &dai, &set));
  VkDescriptorImageInfo infos[2]{};
  VkWriteDescriptorSet writes[2]{};
  for (uint32_t i = 0; i < 2; ++i) {
    infos[i].imageView = views[i];
    infos[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    writes[i] = init<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
    writes[i].dstSet = set;
    writes[i].dstBinding = i;
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    writes[i].pImageInfo = &infos[i];
  }
  vkUpdateDescriptorSets(dev, 2, writes, 0, nullptr);
  auto plci = init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
  // metal2vulkan puts its input attachments in set 3. Empty placeholders
  // preserve the linked layout for this fixture with no other resources.
  VkDescriptorSetLayout empty = VK_NULL_HANDLE;
  std::array<VkDescriptorSetLayout, 4> layouts{};
  if (translated) {
    auto empty_ci =
        init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    VKCHECK(vkCreateDescriptorSetLayout(dev, &empty_ci, nullptr, &empty));
    layouts = {empty, empty, empty, dsl};
    plci.setLayoutCount = layouts.size();
    plci.pSetLayouts = layouts.data();
  } else {
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &dsl;
  }
  VkPipelineLayout pl;
  VKCHECK(vkCreatePipelineLayout(dev, &plci, nullptr, &pl));
  VkShaderModule vs = shader(argv[1]), fs = shader(argv[2]);
  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0] = init<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vs;
  stages[0].pName = "main";
  stages[1] = stages[0];
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = fs;
  auto vertex =
      init<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
  auto ia = init<VkPipelineInputAssemblyStateCreateInfo>(
      VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkViewport viewport{0, 0, float(W), float(H), 0, 1};
  VkRect2D rect{{0, 0}, {W, H}};
  auto vp = init<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
  vp.viewportCount = vp.scissorCount = 1;
  vp.pViewports = &viewport;
  vp.pScissors = &rect;
  auto raster = init<VkPipelineRasterizationStateCreateInfo>(
      VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.lineWidth = 1;
  auto ms =
      init<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState blends[2]{};
  for (auto& b : blends) b.colorWriteMask = 15;
  auto cb =
      init<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
  cb.flags = VK_PIPELINE_COLOR_BLEND_STATE_CREATE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_BIT_EXT;
  cb.attachmentCount = 2;
  cb.pAttachments = blends;
  auto gp = init<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
  gp.stageCount = 2;
  gp.pStages = stages;
  gp.pVertexInputState = &vertex;
  gp.pInputAssemblyState = &ia;
  gp.pViewportState = &vp;
  gp.pRasterizationState = &raster;
  gp.pMultisampleState = &ms;
  gp.pColorBlendState = &cb;
  gp.layout = pl;
  gp.renderPass = rp;
  auto rendering_info = init<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
  rendering_info.colorAttachmentCount = formats.size();
  rendering_info.pColorAttachmentFormats = formats.data();
  if (dynamic) gp.pNext = &rendering_info;
  auto begin_rendering =
      reinterpret_cast<PFN_vkCmdBeginRendering>(vkGetDeviceProcAddr(dev, "vkCmdBeginRendering"));
  auto end_rendering = reinterpret_cast<PFN_vkCmdEndRendering>(vkGetDeviceProcAddr(dev, "vkCmdEndRendering"));
  if (dynamic && (!begin_rendering || !end_rendering)) return 77;
  VkPipeline pipeline;
  VKCHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gp, nullptr, &pipeline));
  auto bci = init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
  bci.size = N * 5;
  bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  VkBuffer buf;
  VKCHECK(vkCreateBuffer(dev, &bci, nullptr, &buf));
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(dev, buf, &req);
  auto ai = init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = memory_type(
      req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkDeviceMemory memory;
  VKCHECK(vkAllocateMemory(dev, &ai, nullptr, &memory));
  VKCHECK(vkBindBufferMemory(dev, buf, memory, 0));
  void* mapped;
  VKCHECK(vkMapMemory(dev, memory, 0, VK_WHOLE_SIZE, 0, &mapped));
  auto pci = init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
  pci.queueFamilyIndex = qi;
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  VkCommandPool cp;
  VKCHECK(vkCreateCommandPool(dev, &pci, nullptr, &cp));
  auto cai = init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
  cai.commandPool = cp;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  VkCommandBuffer cmd;
  VKCHECK(vkAllocateCommandBuffers(dev, &cai, &cmd));
  unsigned bad = 0, max_rgb = 0, max_alpha = 0;
  unsigned cases = 0;
  for (bool multiple_draws : {false, true})
    for (unsigned initial_alpha : {0u, 64u, 128u, 255u})
      for (unsigned layers : {1u, 2u, 4u, 8u}) {
        VKCHECK(vkResetCommandBuffer(cmd, 0));
        auto begin = init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        VKCHECK(vkBeginCommandBuffer(cmd, &begin));
        VkClearValue clear[2]{};
        std::array<int, 3> code{486, 435, 282};
        int a = initial_alpha;
        for (int j = 0; j < 3; ++j) clear[0].color.float32[j] = float(code[j]) / 1023;
        clear[1].color.float32[0] = float(a) / 255;
        auto bi = init<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
        bi.renderPass = rp;
        bi.framebuffer = fb;
        bi.renderArea = rect;
        bi.clearValueCount = 2;
        bi.pClearValues = clear;
        if (dynamic) {
          VkImageMemoryBarrier barriers[2]{};
          VkRenderingAttachmentInfo attachments[2]{};
          for (unsigned i = 0; i < 2; ++i) {
            barriers[i] = init<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
            barriers[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barriers[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
            barriers[i].srcQueueFamilyIndex = barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barriers[i].dstAccessMask =
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
            barriers[i].image = images[i].image;
            barriers[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            attachments[i] = init<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
            attachments[i].imageView = views[i];
            attachments[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachments[i].clearValue = clear[i];
          }
          vkCmdPipelineBarrier(
              cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
              nullptr, 0, nullptr, 2, barriers);
          auto render = init<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
          render.renderArea = rect;
          render.layerCount = 1;
          render.colorAttachmentCount = 2;
          render.pColorAttachments = attachments;
          begin_rendering(cmd, &render);
        } else
          vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, translated ? 3 : 0, 1, &set, 0,
                                nullptr);
        // Exercise both overlap within one draw and overlap across draws. The
        // ordered-access extension supplies the dependency in rasterization order.
        if (multiple_draws) {
          for (unsigned k = 0; k < layers; ++k) vkCmdDraw(cmd, 3, 1, 0, k);
        } else
          vkCmdDraw(cmd, 3, layers, 0, 0);
        if (dynamic) {
          end_rendering(cmd);
          VkImageMemoryBarrier barriers[2]{};
          for (unsigned i = 0; i < 2; ++i) {
            barriers[i] = init<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
            barriers[i].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
            barriers[i].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barriers[i].srcQueueFamilyIndex = barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barriers[i].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            barriers[i].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            barriers[i].image = images[i].image;
            barriers[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
          }
          vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, barriers);
        } else
          vkCmdEndRenderPass(cmd);
        for (unsigned i = 0; i < 2; ++i) {
          VkBufferImageCopy copy{};
          copy.bufferOffset = i ? N * 4 : 0;
          copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
          copy.imageExtent = {W, H, 1};
          vkCmdCopyImageToBuffer(cmd, images[i].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &copy);
        }
        VKCHECK(vkEndCommandBuffer(cmd));
        auto submit = init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        VKCHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VKCHECK(vkQueueWaitIdle(queue));
        for (unsigned k = 0; k < layers; ++k) {
          const double src[2][3] = {{.25, -.125, .375}, {-.2, .4, .1}};
          const double da = double(a) / 255;
          for (int j = 0; j < 3; ++j)
            code[j] = std::clamp(int(std::nearbyint(code[j] + src[k % 2][j] * (1 - da) * 510)), 0, 1023);
          a = std::clamp(int(std::nearbyint(a + (k % 2 ? .5 : .25) * (255 - a))), 0, 255);
        }
        auto* rgb = static_cast<uint32_t*>(mapped);
        auto* alpha = static_cast<uint8_t*>(mapped) + N * 4;
        for (unsigned i = 0; i < N; ++i) {
          if (rgb[i] >> 30) ++bad;  // unused XR10 color-plane bits must remain zero
          const int actual[3] = {int((rgb[i] >> 20) & 1023), int((rgb[i] >> 10) & 1023), int(rgb[i] & 1023)};
          for (int j = 0; j < 3; ++j) {
            unsigned e = std::abs(actual[j] - code[j]);
            max_rgb = std::max(max_rgb, e);
            if (e > 1) ++bad;
          }
          unsigned e = std::abs(int(alpha[i]) - a);
          max_alpha = std::max(max_alpha, e);
          if (e > 1) ++bad;
        }
        std::printf("  %s a0=%3u layers=%u: RGB %d,%d,%d expected %d,%d,%d; alpha %u expected %d\n",
                    multiple_draws ? "multi-draw" : "instanced", initial_alpha, layers,
                    int((rgb[0] >> 20) & 1023), int((rgb[0] >> 10) & 1023), int(rgb[0] & 1023), code[0],
                    code[1], code[2], unsigned(alpha[0]), a);
        ++cases;
      }
  std::printf(
      "Ordered two-plane destination-over: %u cases, %u pixels; max RGB error %u codes, alpha %u codes; "
      "mismatches %u\n",
      cases, cases * N, max_rgb, max_alpha, bad);
  vkUnmapMemory(dev, memory);
  vkDestroyCommandPool(dev, cp, nullptr);
  vkDestroyBuffer(dev, buf, nullptr);
  vkFreeMemory(dev, memory, nullptr);
  vkDestroyPipeline(dev, pipeline, nullptr);
  vkDestroyShaderModule(dev, vs, nullptr);
  vkDestroyShaderModule(dev, fs, nullptr);
  vkDestroyPipelineLayout(dev, pl, nullptr);
  vkDestroyDescriptorPool(dev, pool, nullptr);
  vkDestroyDescriptorSetLayout(dev, dsl, nullptr);
  if (empty) vkDestroyDescriptorSetLayout(dev, empty, nullptr);
  if (fb) vkDestroyFramebuffer(dev, fb, nullptr);
  if (rp) vkDestroyRenderPass(dev, rp, nullptr);
  for (auto& im : images) {
    vkDestroyImageView(dev, im.view, nullptr);
    vkDestroyImage(dev, im.image, nullptr);
    vkFreeMemory(dev, im.memory, nullptr);
  }
  vkDestroyDevice(dev, nullptr);
  vkDestroyInstance(inst, nullptr);
  return bad ? 1 : 0;
}
