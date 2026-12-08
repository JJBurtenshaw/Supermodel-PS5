/**
 ** Supermodel
 ** A Sega Model Series Arcade Emulator.
 **
 ** This file is part of Supermodel.
 **
 ** Supermodel is free software: you can redistribute it and/or modify it under
 ** the terms of the GNU General Public License as published by the Free
 ** Software Foundation, either version 3 of the License, or (at your option)
 ** any later version.
 **/

/*
 * VkPresenter.cpp (PS5, Vulkan build)
 *
 * See VkPresenter.h. The device, the display-plane swapchain and the frames
 * are one Vulkan3D::CVulkanContext (Graphics/Vulkan3D, from tattoohanz's
 * Supermodel-PS5, after Igloo-Garage's Supermodel-VK), shared with the Model 3
 * renderer: the CPU-drawn systems and the menu draw into its frames with a
 * textured quad and Dear ImGui (dynamic rendering).
 *
 * The bring-up test keeps the earlier stand-alone presenter
 * (ps5/vulkan/VkPresenterStandalone.cpp).
 */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#include "VkPresenter.h"
#include "BlitShaders.h"
#include "Display.h"

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include "volk/volk.h"
#include "Graphics/Vulkan3D/VulkanContext.h"
#include "Graphics/Vulkan3D/VulkanCommon.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>

extern "C" PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char *name);

namespace PS5Vk
{

static const int kFrames = (int)Vulkan3D::kMaxFramesInFlight;
static const int kMaxSource = 2048;   // the largest CPU frame (each side)

struct Slot
{
  VkBuffer staging = VK_NULL_HANDLE;
  VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
  void *mapped = nullptr;
  VkImage image = VK_NULL_HANDLE;   // the CPU frame, sampled
  VkDeviceMemory imageMemory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkDescriptorSet set[2] = {};      // [0] bilinear, [1] nearest
  int width = 0, height = 0;
  VkFormat format = VK_FORMAT_UNDEFINED;
  bool used = false;
};

static struct State
{
  bool open = false;
  Vulkan3D::CVulkanContext *context = nullptr;
  VkDevice device = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent = {};
  VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool pool = VK_NULL_HANDLE;
  VkSampler linear = VK_NULL_HANDLE, nearest = VK_NULL_HANDLE;
  VkCommandPool uploadPool = VK_NULL_HANDLE;   // one-off texture uploads
  Slot slots[kFrames];
  double hz = 60.0;
  char description[640] = "";
  // stats
  unsigned frames = 0;
  double since = 0, lastPresent = 0, worstGap = 0, acquireMs = 0, fenceMs = 0, worstPresent = 0;
  unsigned worstGapFrame = 0;
  double phaseWorst[6] = {};
  double slowAt[8] = {};
  unsigned slowCount = 0;
  double openedAt = 0;
  // where the CPU picture was drawn in the frame kept by the last grab (w 0: none, or a scene)
  int grabX = 0, grabY = 0, grabW = 0, grabH = 0;
} S;

static LogFn s_log = nullptr;

static void Log(const char *fmt, ...)
{
  char line[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  if (s_log)
    s_log("%s", line);
  else
    printf("[ps5-vk] %s\n", line);
}

void SetLog(LogFn log)
{
  s_log = log;
}

static double Now()
{
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

#define CHECK(call, what)                                         \
  do                                                              \
  {                                                               \
    VkResult r_ = (call);                                         \
    if (r_ != VK_SUCCESS)                                         \
    {                                                             \
      snprintf(error, size, "%s failed (%d)", what, (int)r_);     \
      return false;                                               \
    }                                                             \
  } while (0)

static int MemoryType(uint32_t bits, VkMemoryPropertyFlags want)
{
  VkPhysicalDeviceMemoryProperties m;
  vkGetPhysicalDeviceMemoryProperties(S.context->PhysicalDevice(), &m);
  for (uint32_t i = 0; i < m.memoryTypeCount; i++)
    if ((bits & (1u << i)) && (m.memoryTypes[i].propertyFlags & want) == want)
      return (int)i;
  return -1;
}

static bool Allocate(const VkMemoryRequirements &req, VkMemoryPropertyFlags want, VkDeviceMemory *out)
{
  int type = MemoryType(req.memoryTypeBits, want);
  if (type < 0)
    return false;
  VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = (uint32_t)type;
  return vkAllocateMemory(S.device, &ai, nullptr, out) == VK_SUCCESS;
}

static void Barrier(VkCommandBuffer cb, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags srcAccess,
                    VkAccessFlags dstAccess, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage)
{
  VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
  b.oldLayout = from;
  b.newLayout = to;
  b.srcAccessMask = srcAccess;
  b.dstAccessMask = dstAccess;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  b.subresourceRange.levelCount = 1;
  b.subresourceRange.layerCount = 1;
  vkCmdPipelineBarrier(cb, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

static bool CreatePipeline(char *error, size_t size)
{
  VkDescriptorSetLayoutBinding binding = {};
  binding.binding = 0;
  binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  binding.descriptorCount = 1;
  binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  VkDescriptorSetLayoutCreateInfo dsl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
  dsl.bindingCount = 1;
  dsl.pBindings = &binding;
  CHECK(vkCreateDescriptorSetLayout(S.device, &dsl, nullptr, &S.setLayout), "vkCreateDescriptorSetLayout");
  VkPushConstantRange push = { VK_SHADER_STAGE_VERTEX_BIT, 0, 32 };
  VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
  pl.setLayoutCount = 1;
  pl.pSetLayouts = &S.setLayout;
  pl.pushConstantRangeCount = 1;
  pl.pPushConstantRanges = &push;
  CHECK(vkCreatePipelineLayout(S.device, &pl, nullptr, &S.layout), "vkCreatePipelineLayout");

  VkShaderModule vert, frag;
  VkShaderModuleCreateInfo sm = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
  sm.codeSize = sizeof(kBlitVert);
  sm.pCode = kBlitVert;
  CHECK(vkCreateShaderModule(S.device, &sm, nullptr, &vert), "vkCreateShaderModule (vertex)");
  sm.codeSize = sizeof(kBlitFrag);
  sm.pCode = kBlitFrag;
  CHECK(vkCreateShaderModule(S.device, &sm, nullptr, &frag), "vkCreateShaderModule (fragment)");
  VkPipelineShaderStageCreateInfo stages[2] = {
    { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vert, "main" },
    { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main" },
  };
  VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
  VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
  VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState blend = {};
  blend.colorWriteMask = 0xf;
  VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
  cb.attachmentCount = 1;
  cb.pAttachments = &blend;
  VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
  VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dyn;
  VkPipelineRenderingCreateInfo rendering = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
  rendering.colorAttachmentCount = 1;
  rendering.pColorAttachmentFormats = &S.format;
  VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
  gp.pNext = &rendering;
  gp.stageCount = 2;
  gp.pStages = stages;
  gp.pVertexInputState = &vi;
  gp.pInputAssemblyState = &ia;
  gp.pViewportState = &vp;
  gp.pRasterizationState = &rs;
  gp.pMultisampleState = &ms;
  gp.pColorBlendState = &cb;
  gp.pDynamicState = &ds;
  gp.layout = S.layout;
  VkResult r = vkCreateGraphicsPipelines(S.device, VK_NULL_HANDLE, 1, &gp, nullptr, &S.pipeline);
  vkDestroyShaderModule(S.device, vert, nullptr);
  vkDestroyShaderModule(S.device, frag, nullptr);
  CHECK(r, "vkCreateGraphicsPipelines");

  VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
  si.magFilter = si.minFilter = VK_FILTER_LINEAR;
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  si.maxLod = 0.0f;
  CHECK(vkCreateSampler(S.device, &si, nullptr, &S.linear), "vkCreateSampler");
  si.magFilter = si.minFilter = VK_FILTER_NEAREST;
  CHECK(vkCreateSampler(S.device, &si, nullptr, &S.nearest), "vkCreateSampler");

  VkDescriptorPoolSize poolSize = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * kFrames };
  VkDescriptorPoolCreateInfo dp = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
  dp.maxSets = 2 * kFrames;
  dp.poolSizeCount = 1;
  dp.pPoolSizes = &poolSize;
  CHECK(vkCreateDescriptorPool(S.device, &dp, nullptr, &S.pool), "vkCreateDescriptorPool");

  VkCommandPoolCreateInfo cp = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
  cp.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
  cp.queueFamilyIndex = S.context->QueueFamily();
  CHECK(vkCreateCommandPool(S.device, &cp, nullptr, &S.uploadPool), "vkCreateCommandPool");

  for (Slot &slot : S.slots)
  {
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bi.size = (VkDeviceSize)kMaxSource * kMaxSource * 4;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    CHECK(vkCreateBuffer(S.device, &bi, nullptr, &slot.staging), "vkCreateBuffer (staging)");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(S.device, slot.staging, &req);
    if (!Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &slot.stagingMemory))
    {
      snprintf(error, size, "no host-visible memory for the staging buffer");
      return false;
    }
    CHECK(vkBindBufferMemory(S.device, slot.staging, slot.stagingMemory, 0), "vkBindBufferMemory");
    CHECK(vkMapMemory(S.device, slot.stagingMemory, 0, VK_WHOLE_SIZE, 0, &slot.mapped), "vkMapMemory");

    VkDescriptorSetLayout layouts[2] = { S.setLayout, S.setLayout };
    VkDescriptorSetAllocateInfo da = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    da.descriptorPool = S.pool;
    da.descriptorSetCount = 2;
    da.pSetLayouts = layouts;
    CHECK(vkAllocateDescriptorSets(S.device, &da, slot.set), "vkAllocateDescriptorSets");
  }
  return true;
}

static void DestroySourceImage(Slot &slot)
{
  if (slot.view)
    vkDestroyImageView(S.device, slot.view, nullptr);
  if (slot.image)
    vkDestroyImage(S.device, slot.image, nullptr);
  if (slot.imageMemory)
    vkFreeMemory(S.device, slot.imageMemory, nullptr);
  slot.view = VK_NULL_HANDLE;
  slot.image = VK_NULL_HANDLE;
  slot.imageMemory = VK_NULL_HANDLE;
  slot.width = slot.height = 0;
  slot.used = false;
}

static bool SourceImage(Slot &slot, int width, int height, VkFormat format)
{
  if (slot.image && slot.width == width && slot.height == height && slot.format == format)
    return true;
  // The slot's last use has finished: the context's BeginFrame waited for its fence.
  DestroySourceImage(slot);
  VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = format;
  ii.extent = { (uint32_t)width, (uint32_t)height, 1 };
  ii.mipLevels = 1;
  ii.arrayLayers = 1;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  if (vkCreateImage(S.device, &ii, nullptr, &slot.image) != VK_SUCCESS)
    return false;
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(S.device, slot.image, &req);
  if (!Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &slot.imageMemory) && !Allocate(req, 0, &slot.imageMemory))
    return false;
  vkBindImageMemory(S.device, slot.image, slot.imageMemory, 0);
  VkImageViewCreateInfo v = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
  v.image = slot.image;
  v.viewType = VK_IMAGE_VIEW_TYPE_2D;
  v.format = format;
  v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  v.subresourceRange.levelCount = 1;
  v.subresourceRange.layerCount = 1;
  if (vkCreateImageView(S.device, &v, nullptr, &slot.view) != VK_SUCCESS)
    return false;
  for (int i = 0; i < 2; i++)
  {
    VkDescriptorImageInfo info = { i == 0 ? S.linear : S.nearest, slot.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = slot.set[i];
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &info;
    vkUpdateDescriptorSets(S.device, 1, &w, 0, nullptr);
  }
  slot.width = width;
  slot.height = height;
  slot.format = format;
  slot.used = false;
  return true;
}

static void DestroyPipeline()
{
  for (Slot &slot : S.slots)
  {
    DestroySourceImage(slot);
    if (slot.staging)
      vkDestroyBuffer(S.device, slot.staging, nullptr);
    if (slot.stagingMemory)
      vkFreeMemory(S.device, slot.stagingMemory, nullptr);
    slot = Slot();
  }
  if (S.uploadPool)
    vkDestroyCommandPool(S.device, S.uploadPool, nullptr);
  if (S.pool)
    vkDestroyDescriptorPool(S.device, S.pool, nullptr);
  if (S.linear)
    vkDestroySampler(S.device, S.linear, nullptr);
  if (S.nearest)
    vkDestroySampler(S.device, S.nearest, nullptr);
  if (S.pipeline)
    vkDestroyPipeline(S.device, S.pipeline, nullptr);
  if (S.layout)
    vkDestroyPipelineLayout(S.device, S.layout, nullptr);
  if (S.setLayout)
    vkDestroyDescriptorSetLayout(S.device, S.setLayout, nullptr);
  S.uploadPool = VK_NULL_HANDLE;
  S.pool = VK_NULL_HANDLE;
  S.linear = S.nearest = VK_NULL_HANDLE;
  S.pipeline = VK_NULL_HANDLE;
  S.layout = VK_NULL_HANDLE;
  S.setLayout = VK_NULL_HANDLE;
}

bool Open(const Options &options, char *error, size_t size)
{
  if (S.open)
    return true;
  const double t0 = Now();
  PS5DisplayWant(options.width, options.height);
  S.context = new Vulkan3D::CVulkanContext();
  if (S.context->InitDevice(PS5DisplayWindow(), false, true, "") != Result::OKAY)
  {
    snprintf(error, size, "the Vulkan device didn't start (%s)", PS5DisplayError());
    delete S.context;
    S.context = nullptr;
    return false;
  }
  S.device = S.context->Device();
  S.format = S.context->SwapFormat();
  S.extent = S.context->Extent();
  S.hz = PS5DisplayRefreshMilliHz() / 1000.0;
  if (S.hz <= 1.0)
    S.hz = 60.0;
  {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(S.context->PhysicalDevice(), &p);
    Log("vulkan: GPU %s, Vulkan %u.%u.%u (%s), %u swapchain images", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
        VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion),
        S.context->IsVulkan13() ? "1.3 core" : "1.2 extensions", S.context->SwapImageCount());
  }
  snprintf(S.description, sizeof(S.description), "%ux%u @ %.2f Hz; %s", S.extent.width, S.extent.height, S.hz,
           PS5DisplayDescribe());
  if (!CreatePipeline(error, size))
  {
    Close();
    return false;
  }
  S.open = true;
  S.since = Now();
  S.openedAt = S.since;
  Log("vulkan: open in %.0f ms: %s", (S.since - t0) * 1000.0, S.description);
  return true;
}

void Close()
{
  if (S.context)
  {
    if (S.device)
      vkDeviceWaitIdle(S.device);
    if (S.device)
      DestroyPipeline();
    S.context->Shutdown();
    delete S.context;
  }
  S.context = nullptr;
  S.device = VK_NULL_HANDLE;
  S.open = false;
}

bool IsOpen()
{
  return S.open;
}

void *Context()
{
  return S.open ? (void *)S.context : nullptr;
}

bool RequestScreenshot(const std::string &path)
{
  if (!S.open || !S.context || !S.context->ScreenshotsAvailable())
    return false;
  S.context->RequestScreenshot(path);
  return true;
}

void RequestGrab()
{
  S.grabW = S.grabH = 0;   // (set again by the frame kept, when Present draws it)
  if (S.open && S.context)
    S.context->RequestGrab();
}

bool TakeGrab(std::vector<uint8_t> &rgba, int &width, int &height)
{
  return S.open && S.context && S.context->TakeGrab(rgba, width, height);
}

bool GrabPictureRect(int &x, int &y, int &w, int &h)
{
  if (S.grabW <= 0 || S.grabH <= 0)
    return false;
  x = S.grabX;
  y = S.grabY;
  w = S.grabW;
  h = S.grabH;
  return true;
}

bool PresentRGBA(const uint32_t *pixels, int width, int height, int pitch, float aspect, bool smooth)
{
  Picture p;
  p.pixels = pixels;
  p.width = width;
  p.height = height;
  p.pitch = pitch;
  p.aspect = aspect;
  p.smooth = smooth;
  return Present(p);
}

bool Present(const Picture &picture, OverlayFn overlay, void *user)
{
  const uint32_t *pixels = picture.pixels;
  const int width = picture.width, height = picture.height;
  const int pitch = picture.pitch ? picture.pitch : picture.width;
  if (!S.open)
    return false;
  if (pixels && (width <= 0 || height <= 0 || width > kMaxSource || height > kMaxSource))
  {
    Log("vulkan: a %dx%d picture can't be shown", width, height);
    pixels = nullptr;
  }
  Vulkan3D::CVulkanContext &ctx = *S.context;
  double mark[7];
  const double t = Now();
  mark[0] = t;
  // BeginFrame waits for the slot's fence and acquires the image (both timed together).
  if (!ctx.BeginFrame())
    return false;
  mark[1] = mark[2] = Now();
  S.acquireMs += (mark[2] - t) * 1000.0;
  const int slotIndex = (int)(ctx.FrameIndex() % kFrames);
  Slot &slot = S.slots[slotIndex];
  VkCommandBuffer cb = ctx.Cmd();
  if (picture.scene)
  {
    pixels = nullptr;
    picture.scene((void *)cb, 0, slotIndex, picture.sceneUser);
  }

  // 0xAARRGGBB words are B, G, R, A bytes in memory: a BGRA image, no conversion.
  const VkFormat format = picture.argb ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
  if (pixels && !SourceImage(slot, width, height, format))
  {
    Log("vulkan: can't make a %dx%d image", width, height);
    pixels = nullptr;
  }
  if (pixels)
  {
    uint8_t *dst = (uint8_t *)slot.mapped;
    if (pitch == width)
      memcpy(dst, pixels, (size_t)width * height * 4);
    else
      for (int y = 0; y < height; y++)
        memcpy(dst + (size_t)y * width * 4, pixels + (size_t)y * pitch, (size_t)width * 4);
  }
  mark[3] = Now();

  if (pixels)
  {
    Barrier(cb, slot.image, slot.used ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy copy = {};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = { (uint32_t)width, (uint32_t)height, 1 };
    vkCmdCopyBufferToImage(cb, slot.staging, slot.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    Barrier(cb, slot.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    slot.used = true;
  }

  // The screen's image: whatever it held is cleared.
  VkImage swapImage = ctx.SwapImage();
  Vulkan3D::CmdTransition(cb, swapImage, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                          VK_IMAGE_ASPECT_COLOR_BIT);
  const VkExtent2D extent = ctx.Extent();
  VkRenderingAttachmentInfo color = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
  color.imageView = ctx.SwapView();
  color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.clearValue.color.float32[3] = 1.0f;
  VkRenderingInfo rendering = { VK_STRUCTURE_TYPE_RENDERING_INFO };
  rendering.renderArea.extent = extent;
  rendering.layerCount = 1;
  rendering.colorAttachmentCount = 1;
  rendering.pColorAttachments = &color;
  Vulkan3D::CmdBeginRendering(cb, &rendering);
  VkViewport viewport = { 0, 0, (float)extent.width, (float)extent.height, 0, 1 };
  VkRect2D scissor = { { 0, 0 }, extent };
  vkCmdSetViewport(cb, 0, 1, &viewport);
  vkCmdSetScissor(cb, 0, 1, &scissor);
  int drawnX = 0, drawnY = 0, drawnW = 0, drawnH = 0;   // where the picture goes (none: 0)
  if (pixels)
  {
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, S.pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, S.layout, 0, 1, &slot.set[picture.smooth ? 0 : 1], 0,
                            nullptr);
    // The picture fitted to the screen at its aspect ratio, centred.
    float sx = 1.0f, sy = 1.0f;
    if (picture.aspect > 0)
    {
      float screen = (float)extent.width / (float)extent.height;
      if (picture.aspect < screen)
        sx = picture.aspect / screen;
      else
        sy = screen / picture.aspect;
    }
    drawnW = int(sx * extent.width + 0.5f);
    drawnH = int(sy * extent.height + 0.5f);
    drawnX = (int(extent.width) - drawnW) / 2;
    drawnY = (int(extent.height) - drawnH) / 2;
    float v0 = picture.flipY ? 1.0f : 0.0f, v1 = picture.flipY ? 0.0f : 1.0f;
    float push[8] = { -sx, -sy, sx, sy, 0.0f, v0, 1.0f, v1 };
    vkCmdPushConstants(cb, S.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), push);
    vkCmdDraw(cb, 4, 1, 0, 0);
  }
  if (picture.scene)
  {
    picture.scene((void *)cb, 1, slotIndex, picture.sceneUser);
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
  }
  if (overlay)
    overlay((void *)cb, user);
  Vulkan3D::CmdEndRendering(cb);
  const bool grabHeld = ctx.GrabHeld();
  ctx.RecordScreenshotCopy(cb);   // when one was asked for; leaves the image as a colour attachment
  if (!grabHeld && ctx.GrabHeld())
  {
    // this frame is the one kept: where its picture is, for the screenshots taken from it
    S.grabX = drawnX;
    S.grabY = drawnY;
    S.grabW = drawnW;
    S.grabH = drawnH;
  }
  Vulkan3D::CmdTransition(cb, swapImage, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                          VK_IMAGE_ASPECT_COLOR_BIT);
  ctx.MarkSwapchainReady();
  mark[4] = mark[5] = Now();
  ctx.EndFrame();   // submit and present
  const double now = Now();
  mark[6] = now;

  for (int i = 0; i < 6; i++)
    if (mark[i + 1] - mark[i] > S.phaseWorst[i])
      S.phaseWorst[i] = mark[i + 1] - mark[i];
  if (now - t > 0.040)
    S.slowAt[S.slowCount++ % 8] = t - S.openedAt;
  if (now - t > S.worstPresent)
    S.worstPresent = now - t;
  if (S.lastPresent > 0 && now - S.lastPresent > S.worstGap)
  {
    S.worstGap = now - S.lastPresent;
    S.worstGapFrame = S.frames;
  }
  S.lastPresent = now;
  S.frames++;
  return true;
}

void NoteFrame(double startedAt)
{
  // A frame drawn by the Model 3 renderer: counted in the stats as Present() counts its own.
  const double now = Now();
  if (now - startedAt > S.worstPresent)
    S.worstPresent = now - startedAt;
  if (now - startedAt > 0.040)
    S.slowAt[S.slowCount++ % 8] = startedAt - S.openedAt;
  if (S.lastPresent > 0 && now - S.lastPresent > S.worstGap)
  {
    S.worstGap = now - S.lastPresent;
    S.worstGapFrame = S.frames;
  }
  S.lastPresent = now;
  S.frames++;
}

double Clock()
{
  return Now();
}

int FramesInFlight()
{
  return kFrames;
}

int ScreenFormat()
{
  return (int)S.format;
}

double DisplayHz()
{
  return S.hz;
}

int ScreenWidth()
{
  return (int)S.extent.width;
}

int ScreenHeight()
{
  return (int)S.extent.height;
}

const char *Describe()
{
  return S.description;
}

Handles GetHandles()
{
  Handles h;
  if (!S.context)
    return h;
  h.instance = (void *)S.context->Instance();
  h.gpu = (void *)S.context->PhysicalDevice();
  h.device = (void *)S.context->Device();
  h.queue = (void *)S.context->Queue();
  h.renderPass = nullptr;
  h.queueFamily = S.context->QueueFamily();
  h.imageCount = S.context->SwapImageCount();
  h.colorFormat = (int)S.format;
  return h;
}

void *GetInstanceProcAddr()
{
  return (void *)&vk_icdGetInstanceProcAddr;
}

bool CreateTexture(const uint8_t *rgba, int width, int height, Texture *out)
{
  *out = Texture();
  if (!S.open || !rgba || width <= 0 || height <= 0)
    return false;
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkBuffer staging = VK_NULL_HANDLE;
  VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
  const VkDeviceSize bytes = (VkDeviceSize)width * height * 4;
  bool ok = false;
  do
  {
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = { (uint32_t)width, (uint32_t)height, 1 };
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (vkCreateImage(S.device, &ii, nullptr, &image) != VK_SUCCESS)
      break;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(S.device, image, &req);
    if (!Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &memory) && !Allocate(req, 0, &memory))
      break;
    vkBindImageMemory(S.device, image, memory, 0);
    VkImageViewCreateInfo v = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    v.image = image;
    v.viewType = VK_IMAGE_VIEW_TYPE_2D;
    v.format = ii.format;
    v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    v.subresourceRange.levelCount = 1;
    v.subresourceRange.layerCount = 1;
    if (vkCreateImageView(S.device, &v, nullptr, &view) != VK_SUCCESS)
      break;

    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bi.size = bytes;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(S.device, &bi, nullptr, &staging) != VK_SUCCESS)
      break;
    vkGetBufferMemoryRequirements(S.device, staging, &req);
    if (!Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &stagingMemory))
      break;
    vkBindBufferMemory(S.device, staging, stagingMemory, 0);
    void *mapped = nullptr;
    if (vkMapMemory(S.device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
      break;
    memcpy(mapped, rgba, (size_t)bytes);
    vkUnmapMemory(S.device, stagingMemory);

    VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ca.commandPool = S.uploadPool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
    VkCommandBuffer cb;
    if (vkAllocateCommandBuffers(S.device, &ca, &cb) != VK_SUCCESS)
      break;
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &begin);
    Barrier(cb, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy copy = {};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = { (uint32_t)width, (uint32_t)height, 1 };
    vkCmdCopyBufferToImage(cb, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    Barrier(cb, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    vkEndCommandBuffer(cb);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    VkResult r = vkQueueSubmit(S.context->Queue(), 1, &si, VK_NULL_HANDLE);
    if (r == VK_SUCCESS)
      r = vkQueueWaitIdle(S.context->Queue());
    vkFreeCommandBuffers(S.device, S.uploadPool, 1, &cb);
    if (r != VK_SUCCESS)
      break;
    ok = true;
  } while (false);

  if (staging)
    vkDestroyBuffer(S.device, staging, nullptr);
  if (stagingMemory)
    vkFreeMemory(S.device, stagingMemory, nullptr);
  if (!ok)
  {
    if (view)
      vkDestroyImageView(S.device, view, nullptr);
    if (image)
      vkDestroyImage(S.device, image, nullptr);
    if (memory)
      vkFreeMemory(S.device, memory, nullptr);
    Log("vulkan: a %dx%d texture couldn't be made", width, height);
    return false;
  }
  out->view = (void *)view;
  out->sampler = (void *)S.linear;
  out->image = (void *)image;
  out->memory = (void *)memory;
  out->width = width;
  out->height = height;
  return true;
}

void FreeTexture(Texture *texture)
{
  if (!texture || !S.device)
    return;
  vkDeviceWaitIdle(S.device);
  if (texture->view)
    vkDestroyImageView(S.device, (VkImageView)texture->view, nullptr);
  if (texture->image)
    vkDestroyImage(S.device, (VkImage)texture->image, nullptr);
  if (texture->memory)
    vkFreeMemory(S.device, (VkDeviceMemory)texture->memory, nullptr);
  *texture = Texture();
}

Stats TakeStats()
{
  Stats s;
  double now = Now();
  s.frames = S.frames;
  s.seconds = now - S.since;
  s.worstGapMs = S.worstGap * 1000.0;
  s.acquireMs = S.acquireMs;
  s.fenceMs = S.fenceMs;
  s.worstPresentMs = S.worstPresent * 1000.0;
  s.worstGapFrame = S.worstGapFrame;
  for (int i = 0; i < 6; i++)
  {
    s.phaseWorstMs[i] = S.phaseWorst[i] * 1000.0;
    S.phaseWorst[i] = 0;
  }
  s.slowCount = S.slowCount < 8 ? S.slowCount : 8;
  for (unsigned i = 0; i < s.slowCount; i++)
    s.slowAt[i] = S.slowAt[(S.slowCount - s.slowCount + i) % 8];
  S.slowCount = 0;
  S.worstPresent = 0;
  S.worstGapFrame = 0;
  S.frames = 0;
  S.since = now;
  S.worstGap = 0;
  S.acquireMs = S.fenceMs = 0;
  return s;
}

} // namespace PS5Vk
