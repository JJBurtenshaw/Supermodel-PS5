/**
 ** Supermodel
 ** A Sega Model 3 Arcade Emulator.
 **
 ** This file is part of Supermodel.
 **
 ** Supermodel is free software: you can redistribute it and/or modify it under
 ** the terms of the GNU General Public License as published by the Free
 ** Software Foundation, either version 3 of the License, or (at your option)
 ** any later version.
 **/

/*
 * VkPresenter.cpp
 *
 * See VkPresenter.h. The display and swapchain set-up follows StubStation-PS5's
 * src/platform/vk/vk_present.c (JJBurtenshaw, GPL-3.0-or-later).
 */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#include "VkPresenter.h"
#include "BlitShaders.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#if defined(__PROSPERO__) || defined(SUPERMODEL_PS5)
// RADV is linked into the title: its ICD entry point stands in for the loader.
extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *name);
static PFN_vkVoidFunction GetInstanceProc(VkInstance instance, const char *name)
{
  return vk_icdGetInstanceProcAddr(instance, name);
}
#else
// Elsewhere (a syntax check on the build machine): the system's loader.
extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char *name);
static PFN_vkVoidFunction GetInstanceProc(VkInstance instance, const char *name)
{
  return vkGetInstanceProcAddr(instance, name);
}
#endif

namespace PS5Vk
{

#define INSTANCE_FUNCS(X) \
  X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) \
  X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
  X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkGetPhysicalDeviceDisplayPropertiesKHR) \
  X(vkGetDisplayModePropertiesKHR) X(vkGetPhysicalDeviceDisplayPlanePropertiesKHR) \
  X(vkGetDisplayPlaneSupportedDisplaysKHR) X(vkGetDisplayPlaneCapabilitiesKHR) \
  X(vkCreateDisplayPlaneSurfaceKHR) X(vkDestroySurfaceKHR) \
  X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
  X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define DEVICE_FUNCS(X) \
  X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkCreateSwapchainKHR) \
  X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) \
  X(vkQueuePresentKHR) X(vkQueueSubmit) X(vkCreateImageView) X(vkDestroyImageView) \
  X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
  X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) \
  X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkCreateRenderPass) \
  X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) \
  X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) \
  X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
  X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) \
  X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
  X(vkCreateSampler) X(vkDestroySampler) X(vkCreateCommandPool) X(vkDestroyCommandPool) \
  X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
  X(vkResetCommandBuffer) X(vkCmdPipelineBarrier) X(vkCmdCopyBufferToImage) \
  X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline) \
  X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) X(vkCmdDraw) X(vkCmdSetViewport) \
  X(vkCmdSetScissor) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) \
  X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkQueueWaitIdle) X(vkFreeCommandBuffers)

#define DECLARE(name) static PFN_##name name;
INSTANCE_FUNCS(DECLARE)
DEVICE_FUNCS(DECLARE)
#undef DECLARE

static const int kFrames = 2;       // frames in flight
static const int kMaxImages = 8;
static const int kMaxSource = 2048; // the largest CPU frame (each side)

struct Slot
{
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkSemaphore acquired = VK_NULL_HANDLE;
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
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice gpu = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent = {};
  uint32_t imageCount = 0;
  VkImage images[kMaxImages] = {};
  VkImageView views[kMaxImages] = {};
  VkFramebuffer framebuffers[kMaxImages] = {};
  VkSemaphore rendered[kMaxImages] = {};
  VkRenderPass pass = VK_NULL_HANDLE;
  VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool pool = VK_NULL_HANDLE;
  VkSampler linear = VK_NULL_HANDLE, nearest = VK_NULL_HANDLE;
  VkCommandPool commandPool = VK_NULL_HANDLE;
  Slot slots[kFrames];
  int slot = 0;
  double hz = 60.0;
  char description[512] = "";
  // stats
  unsigned frames = 0;
  double since = 0, lastPresent = 0, worstGap = 0, acquireMs = 0, fenceMs = 0, worstPresent = 0;
  unsigned worstGapFrame = 0;
  // the longest time in each part of Present() (fence, acquire, upload, record, submit, present)
  double phaseWorst[6] = {};
  double slowAt[8] = {};   // when (seconds since open) the last presents over 40 ms began
  unsigned slowCount = 0;
  double openedAt = 0;
} S;

static LogFn s_log = nullptr;

static void Log(const char *fmt, ...)
{
  char line[768];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  if (s_log)
    s_log("%s", line);
  else
    fprintf(stderr, "%s\n", line);
}

void SetLog(LogFn log)
{
  s_log = log;
}

static double Now()
{
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

#define CHECK(call, what) \
  do { \
    VkResult r_ = (call); \
    if (r_ != VK_SUCCESS) { snprintf(error, size, "%s failed (%d)", what, (int)r_); return false; } \
  } while (0)

static int MemoryType(uint32_t bits, VkMemoryPropertyFlags want)
{
  VkPhysicalDeviceMemoryProperties m;
  vkGetPhysicalDeviceMemoryProperties(S.gpu, &m);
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
  VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
  info.allocationSize = req.size;
  info.memoryTypeIndex = (uint32_t)type;
  return vkAllocateMemory(S.device, &info, nullptr, out) == VK_SUCCESS;
}

static void Barrier(VkCommandBuffer cb, VkImage image, VkImageLayout from, VkImageLayout to,
                    VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags src, VkPipelineStageFlags dst)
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
  vkCmdPipelineBarrier(cb, src, dst, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// ------------------------------------------------------------------ set-up

static bool CreateInstance(char *error, size_t size)
{
  auto create = (PFN_vkCreateInstance)GetInstanceProc(VK_NULL_HANDLE, "vkCreateInstance");
  if (!create)
  {
    snprintf(error, size, "the Vulkan driver has no vkCreateInstance");
    return false;
  }
  auto version = (PFN_vkEnumerateInstanceVersion)GetInstanceProc(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
  uint32_t api = VK_API_VERSION_1_0;
  if (version)
    version(&api);
  Log("vulkan: instance version %u.%u.%u", VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api), VK_API_VERSION_PATCH(api));

  const char *extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_DISPLAY_EXTENSION_NAME };
  VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
  app.pApplicationName = "Supermodel";
  app.pEngineName = "Supermodel";
  app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
  info.pApplicationInfo = &app;
  info.enabledExtensionCount = 2;
  info.ppEnabledExtensionNames = extensions;
  CHECK(create(&info, nullptr, &S.instance), "vkCreateInstance");
#define LOAD_INSTANCE(name) \
  name = (PFN_##name)GetInstanceProc(S.instance, #name); \
  if (!name) { snprintf(error, size, "missing %s", #name); return false; }
  INSTANCE_FUNCS(LOAD_INSTANCE)
#undef LOAD_INSTANCE
  uint32_t n = 1;
  VkResult r = vkEnumeratePhysicalDevices(S.instance, &n, &S.gpu);
  if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || n == 0)
  {
    snprintf(error, size, "no GPU");
    return false;
  }
  VkPhysicalDeviceProperties p;
  vkGetPhysicalDeviceProperties(S.gpu, &p);
  VkPhysicalDeviceMemoryProperties m;
  vkGetPhysicalDeviceMemoryProperties(S.gpu, &m);
  Log("vulkan: GPU %s, Vulkan %u.%u.%u, driver 0x%x", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
      VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion);
  for (uint32_t h = 0; h < m.memoryHeapCount; h++)
    Log("vulkan: memory heap %u: %llu MB%s", h, (unsigned long long)(m.memoryHeaps[h].size >> 20),
        (m.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ? " (device local)" : "");
  for (uint32_t t = 0; t < m.memoryTypeCount; t++)
    Log("vulkan: memory type %u: heap %u, flags 0x%x", t, m.memoryTypes[t].heapIndex, m.memoryTypes[t].propertyFlags);
  return true;
}

static bool CreateSurface(const Options &options, char *error, size_t size)
{
  uint32_t n = 1;
  VkDisplayPropertiesKHR display;
  VkResult r = vkGetPhysicalDeviceDisplayPropertiesKHR(S.gpu, &n, &display);
  if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || n == 0)
  {
    snprintf(error, size, "no display");
    return false;
  }
  Log("vulkan: display \"%s\", %ux%u", display.displayName ? display.displayName : "?",
      display.physicalResolution.width, display.physicalResolution.height);

  VkDisplayModePropertiesKHR modes[32];
  uint32_t modeCount = 32;
  vkGetDisplayModePropertiesKHR(S.gpu, display.display, &modeCount, modes);
  // The size asked for at 60 Hz (or 120 when asked and offered); else the
  // largest mode at that rate; else the first.
  int best = -1, at60 = -1, at120 = -1, big60 = -1, big120 = -1;
  uint64_t area60 = 0, area120 = 0;
  for (uint32_t i = 0; i < modeCount; i++)
  {
    const VkDisplayModeParametersKHR &p = modes[i].parameters;
    Log("vulkan: display mode %u: %ux%u @ %.3f Hz", i, p.visibleRegion.width, p.visibleRegion.height, p.refreshRate / 1000.0);
    bool sizeOk = (int)p.visibleRegion.width == options.width && (int)p.visibleRegion.height == options.height;
    uint64_t area = (uint64_t)p.visibleRegion.width * p.visibleRegion.height;
    bool is60 = p.refreshRate >= 59000 && p.refreshRate <= 61000;
    bool is120 = p.refreshRate >= 119000 && p.refreshRate <= 121000;
    if (sizeOk && is60 && at60 < 0) at60 = (int)i;
    if (sizeOk && is120 && at120 < 0) at120 = (int)i;
    if (is60 && area > area60) { area60 = area; big60 = (int)i; }
    if (is120 && area > area120) { area120 = area; big120 = (int)i; }
  }
  if (at60 < 0) at60 = big60;
  if (at120 < 0) at120 = big120;
  best = at60;
  if (options.want120)
  {
    if (at120 >= 0)
      best = at120;
    else
      Log("vulkan: no 120 Hz mode (the TV, the console's setting or the package has none): 60 Hz");
  }
  if (best < 0)
  {
    if (modeCount == 0)
    {
      snprintf(error, size, "no display modes");
      return false;
    }
    best = 0;
  }
  const VkDisplayModePropertiesKHR &mode = modes[best];

  VkDisplayPlanePropertiesKHR planes[8];
  uint32_t planeCount = 8;
  vkGetPhysicalDeviceDisplayPlanePropertiesKHR(S.gpu, &planeCount, planes);
  uint32_t plane = 0;
  for (uint32_t i = 0; i < planeCount; i++)
  {
    VkDisplayKHR supported[4];
    uint32_t count = 4;
    vkGetDisplayPlaneSupportedDisplaysKHR(S.gpu, i, &count, supported);
    bool ok = false;
    for (uint32_t k = 0; k < count; k++)
      ok |= supported[k] == display.display;
    if (ok)
    {
      plane = i;
      break;
    }
  }
  VkDisplayPlaneCapabilitiesKHR caps;
  vkGetDisplayPlaneCapabilitiesKHR(S.gpu, mode.displayMode, plane, &caps);
  VkDisplayPlaneAlphaFlagBitsKHR alpha = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR;
  if (!(caps.supportedAlpha & alpha))
    for (uint32_t bit = 1; bit <= VK_DISPLAY_PLANE_ALPHA_PER_PIXEL_PREMULTIPLIED_BIT_KHR; bit <<= 1)
      if (caps.supportedAlpha & bit)
      {
        alpha = (VkDisplayPlaneAlphaFlagBitsKHR)bit;
        break;
      }

  VkDisplaySurfaceCreateInfoKHR info = { VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR };
  info.displayMode = mode.displayMode;
  info.planeIndex = plane;
  info.planeStackIndex = plane < planeCount ? planes[plane].currentStackIndex : 0;
  info.transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
  info.globalAlpha = 1.0f;
  info.alphaMode = alpha;
  info.imageExtent = mode.parameters.visibleRegion;
  CHECK(vkCreateDisplayPlaneSurfaceKHR(S.instance, &info, nullptr, &S.surface), "vkCreateDisplayPlaneSurfaceKHR");
  S.hz = mode.parameters.refreshRate / 1000.0;
  int at = snprintf(S.description, sizeof(S.description), "%ux%u @ %.2f Hz; modes:", mode.parameters.visibleRegion.width,
                    mode.parameters.visibleRegion.height, S.hz);
  for (uint32_t i = 0; i < modeCount && at > 0 && at < (int)sizeof(S.description) - 24; i++)
    at += snprintf(S.description + at, sizeof(S.description) - at, " %ux%u@%.0f", modes[i].parameters.visibleRegion.width,
                   modes[i].parameters.visibleRegion.height, modes[i].parameters.refreshRate / 1000.0);
  Log("vulkan: using mode %d (%s)", best, S.description);
  return true;
}

static bool CreateDevice(char *error, size_t size)
{
  VkQueueFamilyProperties families[8];
  uint32_t n = 8;
  vkGetPhysicalDeviceQueueFamilyProperties(S.gpu, &n, families);
  S.family = UINT32_MAX;
  for (uint32_t i = 0; i < n; i++)
  {
    VkBool32 present = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(S.gpu, i, S.surface, &present);
    if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present)
    {
      S.family = i;
      break;
    }
  }
  if (S.family == UINT32_MAX)
  {
    snprintf(error, size, "no queue can draw and present");
    return false;
  }
  float priority = 1.0f;
  VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
  queue.queueFamilyIndex = S.family;
  queue.queueCount = 1;
  queue.pQueuePriorities = &priority;
  const char *extensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
  VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
  info.queueCreateInfoCount = 1;
  info.pQueueCreateInfos = &queue;
  info.enabledExtensionCount = 1;
  info.ppEnabledExtensionNames = extensions;
  CHECK(vkCreateDevice(S.gpu, &info, nullptr, &S.device), "vkCreateDevice");
#define LOAD_DEVICE(name) \
  name = (PFN_##name)vkGetDeviceProcAddr(S.device, #name); \
  if (!name) { snprintf(error, size, "missing %s", #name); return false; }
  DEVICE_FUNCS(LOAD_DEVICE)
#undef LOAD_DEVICE
  vkGetDeviceQueue(S.device, S.family, 0, &S.queue);
  return true;
}

static bool CreateSwapchain(char *error, size_t size)
{
  VkSurfaceCapabilitiesKHR caps;
  CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(S.gpu, S.surface, &caps), "surface capabilities");
  VkSurfaceFormatKHR formats[16];
  uint32_t n = 16;
  vkGetPhysicalDeviceSurfaceFormatsKHR(S.gpu, S.surface, &n, formats);
  if (n == 0)
  {
    snprintf(error, size, "no surface formats");
    return false;
  }
  VkSurfaceFormatKHR chosen = formats[0];
  for (uint32_t i = 0; i < n; i++)
    if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM)
    {
      chosen = formats[i];
      break;
    }
  VkPresentModeKHR presentModes[8];
  uint32_t pm = 8;
  vkGetPhysicalDeviceSurfacePresentModesKHR(S.gpu, S.surface, &pm, presentModes);
  for (uint32_t i = 0; i < pm; i++)
    Log("vulkan: present mode %d offered", (int)presentModes[i]);
  S.format = chosen.format;
  S.extent = caps.currentExtent.width != UINT32_MAX ? caps.currentExtent : VkExtent2D{ 1920, 1080 };
  uint32_t images = caps.minImageCount < 3 ? 3 : caps.minImageCount;
  if (caps.maxImageCount && images > caps.maxImageCount)
    images = caps.maxImageCount;

  VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
  info.surface = S.surface;
  info.minImageCount = images;
  info.imageFormat = chosen.format;
  info.imageColorSpace = chosen.colorSpace;
  info.imageExtent = S.extent;
  info.imageArrayLayers = 1;
  info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
  info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
  info.clipped = VK_TRUE;
  CHECK(vkCreateSwapchainKHR(S.device, &info, nullptr, &S.swapchain), "vkCreateSwapchainKHR");
  S.imageCount = kMaxImages;
  CHECK(vkGetSwapchainImagesKHR(S.device, S.swapchain, &S.imageCount, S.images), "vkGetSwapchainImagesKHR");
  Log("vulkan: swapchain %ux%u, format %d, %u images (min %u)", S.extent.width, S.extent.height, (int)S.format,
      S.imageCount, caps.minImageCount);
  return true;
}

static bool CreatePipeline(char *error, size_t size)
{
  VkAttachmentDescription color = {};
  color.format = S.format;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
  VkSubpassDescription subpass = {};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &ref;
  VkSubpassDependency dep = {};
  dep.srcSubpass = VK_SUBPASS_EXTERNAL;
  dep.dstSubpass = 0;
  dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  VkRenderPassCreateInfo rp = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
  rp.attachmentCount = 1;
  rp.pAttachments = &color;
  rp.subpassCount = 1;
  rp.pSubpasses = &subpass;
  rp.dependencyCount = 1;
  rp.pDependencies = &dep;
  CHECK(vkCreateRenderPass(S.device, &rp, nullptr, &S.pass), "vkCreateRenderPass");

  for (uint32_t i = 0; i < S.imageCount; i++)
  {
    VkImageViewCreateInfo v = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    v.image = S.images[i];
    v.viewType = VK_IMAGE_VIEW_TYPE_2D;
    v.format = S.format;
    v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    v.subresourceRange.levelCount = 1;
    v.subresourceRange.layerCount = 1;
    CHECK(vkCreateImageView(S.device, &v, nullptr, &S.views[i]), "vkCreateImageView (swapchain)");
    VkFramebufferCreateInfo f = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    f.renderPass = S.pass;
    f.attachmentCount = 1;
    f.pAttachments = &S.views[i];
    f.width = S.extent.width;
    f.height = S.extent.height;
    f.layers = 1;
    CHECK(vkCreateFramebuffer(S.device, &f, nullptr, &S.framebuffers[i]), "vkCreateFramebuffer");
    VkSemaphoreCreateInfo s = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    CHECK(vkCreateSemaphore(S.device, &s, nullptr, &S.rendered[i]), "vkCreateSemaphore");
  }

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
  VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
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
  gp.renderPass = S.pass;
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
  cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cp.queueFamilyIndex = S.family;
  CHECK(vkCreateCommandPool(S.device, &cp, nullptr, &S.commandPool), "vkCreateCommandPool");

  for (Slot &slot : S.slots)
  {
    VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ca.commandPool = S.commandPool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(S.device, &ca, &slot.cmd), "vkAllocateCommandBuffers");
    VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    CHECK(vkCreateFence(S.device, &fi, nullptr, &slot.fence), "vkCreateFence");
    VkSemaphoreCreateInfo s = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    CHECK(vkCreateSemaphore(S.device, &s, nullptr, &slot.acquired), "vkCreateSemaphore");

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
  if (slot.view) vkDestroyImageView(S.device, slot.view, nullptr);
  if (slot.image) vkDestroyImage(S.device, slot.image, nullptr);
  if (slot.imageMemory) vkFreeMemory(S.device, slot.imageMemory, nullptr);
  slot.view = VK_NULL_HANDLE;
  slot.image = VK_NULL_HANDLE;
  slot.imageMemory = VK_NULL_HANDLE;
  slot.width = slot.height = 0;
  slot.format = VK_FORMAT_UNDEFINED;
  slot.used = false;
}

// The slot's sampled image at the frame's size (made again when it changes).
static bool SourceImage(Slot &slot, int width, int height, VkFormat format)
{
  if (slot.image && slot.width == width && slot.height == height && slot.format == format)
    return true;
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
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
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
    VkDescriptorImageInfo di = { i == 0 ? S.linear : S.nearest, slot.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = slot.set[i];
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &di;
    vkUpdateDescriptorSets(S.device, 1, &w, 0, nullptr);
  }
  slot.width = width;
  slot.height = height;
  slot.format = format;
  return true;
}

// ------------------------------------------------------------------ public

bool Open(const Options &options, char *error, size_t size)
{
  if (S.open)
    return true;
  S = State();
  double t0 = Now();
  if (!CreateInstance(error, size) || !CreateSurface(options, error, size) || !CreateDevice(error, size) ||
      !CreateSwapchain(error, size) || !CreatePipeline(error, size))
  {
    Log("vulkan: open failed: %s", error);
    Close();
    return false;
  }
  S.open = true;
  S.since = Now();
  S.openedAt = S.since;
  Log("vulkan: open in %.0f ms", (S.since - t0) * 1000.0);
  return true;
}

void Close()
{
  if (S.device)
  {
    vkDeviceWaitIdle(S.device);
    for (Slot &slot : S.slots)
    {
      DestroySourceImage(slot);
      if (slot.mapped) vkUnmapMemory(S.device, slot.stagingMemory);
      if (slot.staging) vkDestroyBuffer(S.device, slot.staging, nullptr);
      if (slot.stagingMemory) vkFreeMemory(S.device, slot.stagingMemory, nullptr);
      if (slot.fence) vkDestroyFence(S.device, slot.fence, nullptr);
      if (slot.acquired) vkDestroySemaphore(S.device, slot.acquired, nullptr);
    }
    if (S.commandPool) vkDestroyCommandPool(S.device, S.commandPool, nullptr);
    if (S.pool) vkDestroyDescriptorPool(S.device, S.pool, nullptr);
    if (S.linear) vkDestroySampler(S.device, S.linear, nullptr);
    if (S.nearest) vkDestroySampler(S.device, S.nearest, nullptr);
    if (S.pipeline) vkDestroyPipeline(S.device, S.pipeline, nullptr);
    if (S.layout) vkDestroyPipelineLayout(S.device, S.layout, nullptr);
    if (S.setLayout) vkDestroyDescriptorSetLayout(S.device, S.setLayout, nullptr);
    for (uint32_t i = 0; i < S.imageCount; i++)
    {
      if (S.framebuffers[i]) vkDestroyFramebuffer(S.device, S.framebuffers[i], nullptr);
      if (S.views[i]) vkDestroyImageView(S.device, S.views[i], nullptr);
      if (S.rendered[i]) vkDestroySemaphore(S.device, S.rendered[i], nullptr);
    }
    if (S.pass) vkDestroyRenderPass(S.device, S.pass, nullptr);
    if (S.swapchain) vkDestroySwapchainKHR(S.device, S.swapchain, nullptr);
    vkDestroyDevice(S.device, nullptr);
  }
  if (S.instance)
  {
    if (S.surface) vkDestroySurfaceKHR(S.instance, S.surface, nullptr);
    vkDestroyInstance(S.instance, nullptr);
  }
  S = State();
}

bool IsOpen()
{
  return S.open;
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
  Slot &slot = S.slots[S.slot];
  S.slot = (S.slot + 1) % kFrames;

  double t = Now();
  vkWaitForFences(S.device, 1, &slot.fence, VK_TRUE, UINT64_MAX);
  double t2 = Now();
  S.fenceMs += (t2 - t) * 1000.0;
  double mark[7];
  mark[0] = t;
  mark[1] = t2;

  uint32_t index = 0;
  VkResult r = vkAcquireNextImageKHR(S.device, S.swapchain, UINT64_MAX, slot.acquired, VK_NULL_HANDLE, &index);
  mark[2] = Now();
  S.acquireMs += (mark[2] - t2) * 1000.0;
  if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR)
  {
    Log("vulkan: vkAcquireNextImageKHR failed (%d)", (int)r);
    return false;
  }
  vkResetFences(S.device, 1, &slot.fence);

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
  VkCommandBuffer cb = slot.cmd;
  vkResetCommandBuffer(cb, 0);
  VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cb, &bi);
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

  VkClearValue clear = {};
  clear.color.float32[3] = 1.0f;
  VkRenderPassBeginInfo rp = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
  rp.renderPass = S.pass;
  rp.framebuffer = S.framebuffers[index];
  rp.renderArea.extent = S.extent;
  rp.clearValueCount = 1;
  rp.pClearValues = &clear;
  vkCmdBeginRenderPass(cb, &rp, VK_SUBPASS_CONTENTS_INLINE);
  VkViewport viewport = { 0, 0, (float)S.extent.width, (float)S.extent.height, 0, 1 };
  VkRect2D scissor = { { 0, 0 }, S.extent };
  vkCmdSetViewport(cb, 0, 1, &viewport);
  vkCmdSetScissor(cb, 0, 1, &scissor);
  if (pixels)
  {
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, S.pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, S.layout, 0, 1, &slot.set[picture.smooth ? 0 : 1], 0, nullptr);
    // The picture fitted to the screen at its aspect ratio, centred.
    float sx = 1.0f, sy = 1.0f;
    if (picture.aspect > 0)
    {
      float screen = (float)S.extent.width / (float)S.extent.height;
      if (picture.aspect < screen)
        sx = picture.aspect / screen;
      else
        sy = screen / picture.aspect;
    }
    float v0 = picture.flipY ? 1.0f : 0.0f, v1 = picture.flipY ? 0.0f : 1.0f;
    float push[8] = { -sx, -sy, sx, sy, 0.0f, v0, 1.0f, v1 };
    vkCmdPushConstants(cb, S.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push), push);
    vkCmdDraw(cb, 4, 1, 0, 0);
  }
  if (overlay)
    overlay((void *)cb, user);
  vkCmdEndRenderPass(cb);
  vkEndCommandBuffer(cb);

  mark[4] = Now();
  VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
  si.waitSemaphoreCount = 1;
  si.pWaitSemaphores = &slot.acquired;
  si.pWaitDstStageMask = &wait;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cb;
  si.signalSemaphoreCount = 1;
  si.pSignalSemaphores = &S.rendered[index];
  r = vkQueueSubmit(S.queue, 1, &si, slot.fence);
  if (r != VK_SUCCESS)
  {
    Log("vulkan: vkQueueSubmit failed (%d)", (int)r);
    return false;
  }
  mark[5] = Now();
  VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &S.rendered[index];
  pi.swapchainCount = 1;
  pi.pSwapchains = &S.swapchain;
  pi.pImageIndices = &index;
  r = vkQueuePresentKHR(S.queue, &pi);
  if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR)
  {
    Log("vulkan: vkQueuePresentKHR failed (%d)", (int)r);
    return false;
  }
  double now = Now();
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
  h.instance = (void *)S.instance;
  h.gpu = (void *)S.gpu;
  h.device = (void *)S.device;
  h.queue = (void *)S.queue;
  h.renderPass = (void *)S.pass;
  h.queueFamily = S.family;
  h.imageCount = S.imageCount;
  return h;
}

void *GetInstanceProcAddr()
{
  return (void *)&GetInstanceProc;
}

bool CreateTexture(const uint8_t *rgba, int width, int height, Texture *out)
{
  *out = Texture();
  if (!S.open || width <= 0 || height <= 0)
    return false;
  const VkDeviceSize bytes = (VkDeviceSize)width * height * 4;
  VkBuffer staging = VK_NULL_HANDLE;
  VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkCommandBuffer cb = VK_NULL_HANDLE;
  bool ok = false;
  do
  {
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bi.size = bytes;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(S.device, &bi, nullptr, &staging) != VK_SUCCESS)
      break;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(S.device, staging, &req);
    if (!Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &stagingMemory))
      break;
    vkBindBufferMemory(S.device, staging, stagingMemory, 0);
    void *mapped = nullptr;
    if (vkMapMemory(S.device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
      break;
    memcpy(mapped, rgba, (size_t)bytes);
    vkUnmapMemory(S.device, stagingMemory);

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
    vkGetImageMemoryRequirements(S.device, image, &req);
    if (!Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &memory) && !Allocate(req, 0, &memory))
      break;
    vkBindImageMemory(S.device, image, memory, 0);
    VkImageViewCreateInfo v = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    v.image = image;
    v.viewType = VK_IMAGE_VIEW_TYPE_2D;
    v.format = VK_FORMAT_R8G8B8A8_UNORM;
    v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    v.subresourceRange.levelCount = 1;
    v.subresourceRange.layerCount = 1;
    if (vkCreateImageView(S.device, &v, nullptr, &view) != VK_SUCCESS)
      break;

    VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ca.commandPool = S.commandPool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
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
    if (vkQueueSubmit(S.queue, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS)
      break;
    vkQueueWaitIdle(S.queue);
    ok = true;
  } while (false);

  if (cb)
    vkFreeCommandBuffers(S.device, S.commandPool, 1, &cb);
  if (staging)
    vkDestroyBuffer(S.device, staging, nullptr);
  if (stagingMemory)
    vkFreeMemory(S.device, stagingMemory, nullptr);
  if (!ok)
  {
    if (view) vkDestroyImageView(S.device, view, nullptr);
    if (image) vkDestroyImage(S.device, image, nullptr);
    if (memory) vkFreeMemory(S.device, memory, nullptr);
    Log("vulkan: can't make a %dx%d texture", width, height);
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
  if (S.open && texture->image)
  {
    vkDeviceWaitIdle(S.device);
    vkDestroyImageView(S.device, (VkImageView)texture->view, nullptr);
    vkDestroyImage(S.device, (VkImage)texture->image, nullptr);
    vkFreeMemory(S.device, (VkDeviceMemory)texture->memory, nullptr);
  }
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
  for (int i = 0; i < 6; i++)
  {
    s.phaseWorstMs[i] = S.phaseWorst[i] * 1000.0;
    S.phaseWorst[i] = 0;
  }
  s.slowCount = S.slowCount < 8 ? S.slowCount : 8;
  for (unsigned i = 0; i < s.slowCount; i++)
    s.slowAt[i] = S.slowAt[(S.slowCount - s.slowCount + i) % 8];
  S.slowCount = 0;
  s.worstGapFrame = S.worstGapFrame;
  S.worstPresent = 0;
  S.worstGapFrame = 0;
  S.frames = 0;
  S.since = now;
  S.worstGap = 0;
  S.acquireMs = S.fenceMs = 0;
  return s;
}

} // namespace PS5Vk
