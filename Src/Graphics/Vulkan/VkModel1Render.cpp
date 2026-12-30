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
 * VkModel1Render.cpp (PS5, Vulkan build)
 *
 * CModel1Render (Model1Render.h) on Vulkan: the Model 1 and Model 2 pictures
 * drawn by the GPU at the screen's resolution, as the OpenGL renderer
 * (Model1Render.cpp) draws them, recorded into the PS5 screen's frames
 * (PS5VkVideo::SubmitScene; the screen's image is the target).
 *
 *  - The tilemap layers (496x384, drawn by the CPU) are textures, scaled with
 *    the UpscaleMode filters.
 *  - Model 1: the polygons the emulation projected (Model1::Frame), grown to
 *    cover like the hardware (AddQuad(), as Model1Render.cpp), a scissor
 *    rectangle per viewport.
 *  - Model 2: MAME's rasterizer as a fragment shader (Shaders/m2.frag), the
 *    board's texture RAM as two R16_UINT images with a mip level per hardware
 *    level, luma RAM, colour tables, palette and gamma as texel buffers;
 *    quads through a geometry shader (Shaders/m2_quad.geom).
 *
 * The shaders are Model1Render.cpp's (see Shaders/, built into
 * Shaders/Model1Shaders.h by Shaders/build-shaders.sh). Clip space is OpenGL's:
 * the viewports have a negative height, and the fragment shaders turn
 * gl_FragCoord into OpenGL's (from the bottom left).
 *
 * Differences from the OpenGL renderer: Transparency=2 (blended) blends each
 * translucent polygon without the stencil, so overlapping ones blend twice;
 * Model 1's polygons above the HUD (command 0x41) are drawn over it whole
 * (OpenGL keeps only their bright pixels).
 */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#include "Graphics/Model1Render.h"
#include "Shaders/Model1Shaders.h"
#include "OSD/PS5/Vulkan/VkPresenter.h"
#include "OSD/PS5/Vulkan/VkVideo.h"
#include "OSD/Logger.h"

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include "volk/volk.h"
#include "Graphics/Vulkan3D/VulkanContext.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

using Model1::SCREEN_WIDTH;
using Model1::SCREEN_HEIGHT;

namespace
{
  const int kMaxSlots = 4;
  const VkDeviceSize kTileBytes = VkDeviceSize(SCREEN_WIDTH) * SCREEN_HEIGHT * 4;
  const VkDeviceSize kSheetBytes = 1024 * 512 * 2;   // the half of texture RAM the rasterizer reads
  const uint32_t kSheetLevels = 10;                  // levels 0-9 (Model1Render.h: M2_SHEET_LEVELS)
  // Model 2's tables: luma RAM, colour tables, palette, gamma (bytes)
  const VkDeviceSize kTableBytes[4] = { 0x8000, 0x6000 * 2, 0x2000 * 2, 256 };
  const VkFormat kTableFormats[4] = { VK_FORMAT_R8_UINT, VK_FORMAT_R16_UINT, VK_FORMAT_R16_UINT, VK_FORMAT_R8_UINT };

  const uint32_t kLog2Table[128] =
  {
      0,   2,   5,   8,  11,  14,  16,  19,  22,  25,  27,  30,  33,  35,  38,  40,
     43,  46,  48,  51,  53,  56,  58,  61,  63,  65,  68,  70,  73,  75,  77,  80,
     82,  84,  87,  89,  91,  93,  96,  98, 100, 102, 104, 106, 109, 111, 113, 115,
    117, 119, 121, 123, 125, 127, 129, 132, 134, 136, 138, 140, 141, 143, 145, 147,
    149, 151, 153, 155, 157, 159, 161, 162, 164, 166, 168, 170, 172, 173, 175, 177,
    179, 181, 182, 184, 186, 188, 189, 191, 193, 194, 196, 198, 200, 201, 203, 205,
    206, 208, 209, 211, 213, 214, 216, 218, 219, 221, 222, 224, 225, 227, 229, 230,
    232, 233, 235, 236, 238, 239, 241, 242, 244, 245, 247, 248, 250, 251, 253, 254
  };

  // The polygons' push constants (Shaders/m2_pc.glsl, m1_quad.*)
  struct PolyPush
  {
    float viewport[4];
    float screenSize[2];
    float xMap[2];
    float fbHeight;
    int32_t transparency;
  };

  struct Buffer
  {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void *mapped = nullptr;
    VkDeviceSize size = 0;
  };

  struct Image
  {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    bool ready = false;   // has been written (else its layout is UNDEFINED)
  };

  struct M1Draw
  {
    VkRect2D scissor;
    uint32_t first, count;
    bool above;
  };
}

struct CModel1Render::VkState
{
  Vulkan3D::CVulkanContext *ctx = nullptr;
  VkDevice device = VK_NULL_HANDLE;
  int slots = 2;
  bool quads = false;   // the Model 2 quad pipelines (a geometry shader)

  VkSampler nearest = VK_NULL_HANDLE, linear = VK_NULL_HANDLE, integer = VK_NULL_HANDLE;
  VkDescriptorSetLayout imageSetLayout = VK_NULL_HANDLE, m2SetLayout = VK_NULL_HANDLE;
  VkPipelineLayout imageLayout = VK_NULL_HANDLE, polyLayout = VK_NULL_HANDLE, m2Layout = VK_NULL_HANDLE;
  VkPipeline imageOpaque = VK_NULL_HANDLE, imageBlend = VK_NULL_HANDLE;
  VkPipeline m1[2] = {}, m2Tri[2] = {}, m2Quad[2] = {};   // [1]: blended (Transparency=2)
  VkDescriptorPool pool = VK_NULL_HANDLE;

  Image sheets[2];        // Model 2 texture RAM 0/1
  bool sheetValid[2] = { false, false };
  const uint32_t *sheetRAM[2] = { nullptr, nullptr };
  Buffer log2;            // the uniform buffer of kLog2Table

  struct Slot
  {
    Buffer staging;       // back, hud, texture RAM 0, texture RAM 1
    Buffer tables;        // Model 2's tables (texel buffers)
    VkDeviceSize tableOffset[4] = {};
    VkBufferView tableViews[4] = {};
    Buffer m2Vertices, m1Vertices;
    Image back, hud;
    VkDescriptorSet backSet = VK_NULL_HANDLE, hudSet = VK_NULL_HANDLE, m2Set = VK_NULL_HANDLE;
  } slot[kMaxSlots];

  // What VkPrepare() decided for VkDraw()
  bool hasTiles = false;
  uint32_t m2Count = 0;
  bool m2Quads = false;
  std::vector<M1Draw> m1Draws;
  bool loggedFirst = false;
};

// ------------------------------------------------------------------ Vulkan helpers

static int MemoryType(VkPhysicalDevice gpu, uint32_t bits, VkMemoryPropertyFlags want)
{
  VkPhysicalDeviceMemoryProperties m;
  vkGetPhysicalDeviceMemoryProperties(gpu, &m);
  for (uint32_t i = 0; i < m.memoryTypeCount; i++)
    if ((bits & (1u << i)) && (m.memoryTypes[i].propertyFlags & want) == want)
      return int(i);
  return -1;
}

static bool AllocateMemory(CModel1Render::VkState *vk, const VkMemoryRequirements &req, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback, VkDeviceMemory *out)
{
  int type = MemoryType(vk->ctx->PhysicalDevice(), req.memoryTypeBits, want);
  if (type < 0)
    type = MemoryType(vk->ctx->PhysicalDevice(), req.memoryTypeBits, fallback);
  if (type < 0)
    return false;
  VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = uint32_t(type);
  return vkAllocateMemory(vk->device, &ai, nullptr, out) == VK_SUCCESS;
}

static void FreeBuffer(CModel1Render::VkState *vk, Buffer &b)
{
  if (b.buffer)
    vkDestroyBuffer(vk->device, b.buffer, nullptr);
  if (b.memory)
    vkFreeMemory(vk->device, b.memory, nullptr);
  b = Buffer();
}

// A host-visible, mapped buffer
static bool MakeBuffer(CModel1Render::VkState *vk, Buffer &b, VkDeviceSize size, VkBufferUsageFlags usage)
{
  FreeBuffer(vk, b);
  VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
  bi.size = size;
  bi.usage = usage;
  if (vkCreateBuffer(vk->device, &bi, nullptr, &b.buffer) != VK_SUCCESS)
    return false;
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(vk->device, b.buffer, &req);
  // device-local and host-visible (the GPU reads it each frame) if there is such memory
  const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  if (!AllocateMemory(vk, req, host | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, host, &b.memory) ||
      vkBindBufferMemory(vk->device, b.buffer, b.memory, 0) != VK_SUCCESS ||
      vkMapMemory(vk->device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped) != VK_SUCCESS)
  {
    FreeBuffer(vk, b);
    return false;
  }
  b.size = size;
  return true;
}

static void FreeImage(CModel1Render::VkState *vk, Image &img)
{
  if (img.view)
    vkDestroyImageView(vk->device, img.view, nullptr);
  if (img.image)
    vkDestroyImage(vk->device, img.image, nullptr);
  if (img.memory)
    vkFreeMemory(vk->device, img.memory, nullptr);
  img = Image();
}

static bool MakeImage(CModel1Render::VkState *vk, Image &img, uint32_t width, uint32_t height, uint32_t levels, VkFormat format)
{
  VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = format;
  ii.extent = { width, height, 1 };
  ii.mipLevels = levels;
  ii.arrayLayers = 1;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  if (vkCreateImage(vk->device, &ii, nullptr, &img.image) != VK_SUCCESS)
    return false;
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(vk->device, img.image, &req);
  if (!AllocateMemory(vk, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &img.memory) ||
      vkBindImageMemory(vk->device, img.image, img.memory, 0) != VK_SUCCESS)
    return false;
  VkImageViewCreateInfo v = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
  v.image = img.image;
  v.viewType = VK_IMAGE_VIEW_TYPE_2D;
  v.format = format;
  v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  v.subresourceRange.levelCount = levels;
  v.subresourceRange.layerCount = 1;
  return vkCreateImageView(vk->device, &v, nullptr, &img.view) == VK_SUCCESS;
}

static void ImageBarrier(VkCommandBuffer cb, VkImage image, uint32_t levels, VkImageLayout from, VkImageLayout to,
                         VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage)
{
  VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
  b.oldLayout = from;
  b.newLayout = to;
  b.srcAccessMask = srcAccess;
  b.dstAccessMask = dstAccess;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  b.subresourceRange.levelCount = levels;
  b.subresourceRange.layerCount = 1;
  vkCmdPipelineBarrier(cb, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

static VkShaderModule Module(VkDevice device, const uint32_t *code, size_t bytes)
{
  VkShaderModuleCreateInfo sm = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
  sm.codeSize = bytes;
  sm.pCode = code;
  VkShaderModule m = VK_NULL_HANDLE;
  vkCreateShaderModule(device, &sm, nullptr, &m);
  return m;
}

struct PipelineDesc
{
  const uint32_t *vert; size_t vertBytes;
  const uint32_t *geom; size_t geomBytes;
  const uint32_t *frag; size_t fragBytes;
  VkPrimitiveTopology topology;
  const VkVertexInputBindingDescription *binding;   // null: no vertex buffer
  const VkVertexInputAttributeDescription *attributes;
  uint32_t attributeCount;
  bool blend;
  VkPipelineLayout layout;
};

static VkPipeline MakePipeline(CModel1Render::VkState *vk, const PipelineDesc &d)
{
  VkShaderModule vert = Module(vk->device, d.vert, d.vertBytes);
  VkShaderModule geom = d.geom ? Module(vk->device, d.geom, d.geomBytes) : VK_NULL_HANDLE;
  VkShaderModule frag = Module(vk->device, d.frag, d.fragBytes);
  VkPipeline pipeline = VK_NULL_HANDLE;
  if (vert && frag && (!d.geom || geom))
  {
    VkPipelineShaderStageCreateInfo stages[3];
    uint32_t n = 0;
    stages[n++] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vert, "main" };
    if (geom)
      stages[n++] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_GEOMETRY_BIT, geom, "main" };
    stages[n++] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main" };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    if (d.binding)
    {
      vi.vertexBindingDescriptionCount = 1;
      vi.pVertexBindingDescriptions = d.binding;
      vi.vertexAttributeDescriptionCount = d.attributeCount;
      vi.pVertexAttributeDescriptions = d.attributes;
    }
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    ia.topology = d.topology;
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
    if (d.blend)
    {
      // OpenGL's glBlendFuncSeparate(SRC_ALPHA, ONE_MINUS_SRC_ALPHA, ONE, ONE_MINUS_SRC_ALPHA)
      blend.blendEnable = VK_TRUE;
      blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      blend.colorBlendOp = VK_BLEND_OP_ADD;
      blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      blend.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkFormat format = VkFormat(PS5Vk::ScreenFormat());
    VkPipelineRenderingCreateInfo rendering = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &format;
    VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    gp.pNext = &rendering;
    gp.stageCount = n;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &ds;
    gp.layout = d.layout;
    if (vkCreateGraphicsPipelines(vk->device, VK_NULL_HANDLE, 1, &gp, nullptr, &pipeline) != VK_SUCCESS)
      pipeline = VK_NULL_HANDLE;
  }
  if (vert)
    vkDestroyShaderModule(vk->device, vert, nullptr);
  if (geom)
    vkDestroyShaderModule(vk->device, geom, nullptr);
  if (frag)
    vkDestroyShaderModule(vk->device, frag, nullptr);
  return pipeline;
}

static void WriteImageSet(CModel1Render::VkState *vk, VkDescriptorSet set, uint32_t binding, VkSampler sampler, VkImageView view)
{
  VkDescriptorImageInfo info = { sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
  VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  w.pImageInfo = &info;
  vkUpdateDescriptorSets(vk->device, 1, &w, 0, nullptr);
}

// ------------------------------------------------------------------ set up

bool CModel1Render::VkInit()
{
  VkShutdown();
  auto *ctx = static_cast<Vulkan3D::CVulkanContext *>(PS5Vk::Context());
  if (!ctx)
  {
    ErrorLog("Model 1/2 renderer: the Vulkan screen isn't open.");
    return false;
  }
  m_vk = new VkState();
  VkState *vk = m_vk;
  vk->ctx = ctx;
  vk->device = ctx->Device();
  vk->slots = std::min(PS5Vk::FramesInFlight(), kMaxSlots);

  auto fail = [&](const char *what)
  {
    ErrorLog("Model 1/2 renderer (Vulkan): %s failed.", what);
    VkShutdown();
    return false;
  };

  // Samplers: the tilemap layers (nearest or linear, as UpscaleMode), the
  // texture RAM (integer texels: nearest, all levels)
  VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
  si.magFilter = si.minFilter = VK_FILTER_NEAREST;
  si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  si.maxLod = 0.0f;
  if (vkCreateSampler(vk->device, &si, nullptr, &vk->nearest) != VK_SUCCESS)
    return fail("vkCreateSampler");
  si.maxLod = float(kSheetLevels);
  if (vkCreateSampler(vk->device, &si, nullptr, &vk->integer) != VK_SUCCESS)
    return fail("vkCreateSampler");
  si.magFilter = si.minFilter = VK_FILTER_LINEAR;
  si.maxLod = 0.0f;
  if (vkCreateSampler(vk->device, &si, nullptr, &vk->linear) != VK_SUCCESS)
    return fail("vkCreateSampler");

  // Set layouts and pipeline layouts
  {
    VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo dsl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    dsl.bindingCount = 1;
    dsl.pBindings = &b;
    if (vkCreateDescriptorSetLayout(vk->device, &dsl, nullptr, &vk->imageSetLayout) != VK_SUCCESS)
      return fail("vkCreateDescriptorSetLayout");
    VkDescriptorSetLayoutBinding m2[7] = {
      { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
      { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
      { 2, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
      { 3, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
      { 4, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
      { 5, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
      { 6, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
    };
    dsl.bindingCount = 7;
    dsl.pBindings = m2;
    if (vkCreateDescriptorSetLayout(vk->device, &dsl, nullptr, &vk->m2SetLayout) != VK_SUCCESS)
      return fail("vkCreateDescriptorSetLayout");

    VkPushConstantRange imagePush = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8 };
    VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &vk->imageSetLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &imagePush;
    if (vkCreatePipelineLayout(vk->device, &pl, nullptr, &vk->imageLayout) != VK_SUCCESS)
      return fail("vkCreatePipelineLayout");
    VkPushConstantRange polyPush = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PolyPush) };
    pl.setLayoutCount = 0;
    pl.pSetLayouts = nullptr;
    pl.pPushConstantRanges = &polyPush;
    if (vkCreatePipelineLayout(vk->device, &pl, nullptr, &vk->polyLayout) != VK_SUCCESS)
      return fail("vkCreatePipelineLayout");
    VkPushConstantRange m2Push = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_GEOMETRY_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PolyPush) };
    if (!ctx->HasGeometryShader())
      m2Push.stageFlags &= ~VK_SHADER_STAGE_GEOMETRY_BIT;
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &vk->m2SetLayout;
    pl.pPushConstantRanges = &m2Push;
    if (vkCreatePipelineLayout(vk->device, &pl, nullptr, &vk->m2Layout) != VK_SUCCESS)
      return fail("vkCreatePipelineLayout");
  }

  // Pipelines
  {
    PipelineDesc d = {};
    d.vert = kM1ImageVert; d.vertBytes = sizeof(kM1ImageVert);
    d.frag = kM1ImageFrag; d.fragBytes = sizeof(kM1ImageFrag);
    d.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    d.layout = vk->imageLayout;
    vk->imageOpaque = MakePipeline(vk, d);
    d.blend = true;
    vk->imageBlend = MakePipeline(vk, d);
    if (!vk->imageOpaque || !vk->imageBlend)
      return fail("the tilemap pipelines");

    VkVertexInputBindingDescription m1Binding = { 0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription m1Attr[3] = {
      { 0, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(Vertex, x)) },
      { 1, 0, VK_FORMAT_R8G8B8A8_UNORM, uint32_t(offsetof(Vertex, color)) },
      { 2, 0, VK_FORMAT_R32_SFLOAT, uint32_t(offsetof(Vertex, moire)) },
    };
    d = {};
    d.vert = kM1QuadVert; d.vertBytes = sizeof(kM1QuadVert);
    d.frag = kM1QuadFrag; d.fragBytes = sizeof(kM1QuadFrag);
    d.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    d.binding = &m1Binding;
    d.attributes = m1Attr;
    d.attributeCount = 3;
    d.layout = vk->polyLayout;
    for (int blend = 0; blend < 2; blend++)
    {
      d.blend = blend != 0;
      vk->m1[blend] = MakePipeline(vk, d);
      if (!vk->m1[blend])
        return fail("the Model 1 pipelines");
    }

    typedef Model2::GPUVertex V;
    VkVertexInputBindingDescription m2Binding = { 0, sizeof(V), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription m2Attr[4] = {
      { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(V, x)) },
      { 1, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(V, u)) },
      { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, uint32_t(offsetof(V, clip)) },
      { 3, 0, VK_FORMAT_R32G32B32_UINT, uint32_t(offsetof(V, header01)) },
    };
    d = {};
    d.vert = kM2Vert; d.vertBytes = sizeof(kM2Vert);
    d.frag = kM2Frag; d.fragBytes = sizeof(kM2Frag);
    d.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    d.binding = &m2Binding;
    d.attributes = m2Attr;
    d.attributeCount = 4;
    d.layout = vk->m2Layout;
    for (int blend = 0; blend < 2; blend++)
    {
      d.blend = blend != 0;
      vk->m2Tri[blend] = MakePipeline(vk, d);
      if (!vk->m2Tri[blend])
        return fail("the Model 2 pipelines");
    }
    if (ctx->HasGeometryShader())
    {
      d.vert = kM2QuadVert; d.vertBytes = sizeof(kM2QuadVert);
      d.geom = kM2QuadGeom; d.geomBytes = sizeof(kM2QuadGeom);
      d.frag = kM2QuadFrag; d.fragBytes = sizeof(kM2QuadFrag);
      d.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
      vk->quads = true;
      for (int blend = 0; blend < 2; blend++)
      {
        d.blend = blend != 0;
        vk->m2Quad[blend] = MakePipeline(vk, d);
        vk->quads = vk->quads && vk->m2Quad[blend];
      }
    }
    if (!vk->quads)
      ErrorLog("Model 1/2 renderer (Vulkan): no geometry shaders, so Model 2 quads aren't drawn (set QuadRendering=0).");
  }

  // Descriptor pool: per slot 2 tilemap sets and a Model 2 set
  {
    VkDescriptorPoolSize sizes[3] = {
      { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, uint32_t(4 * kMaxSlots) },
      { VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, uint32_t(4 * kMaxSlots) },
      { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, uint32_t(kMaxSlots) },
    };
    VkDescriptorPoolCreateInfo dp = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    dp.maxSets = 3 * kMaxSlots;
    dp.poolSizeCount = 3;
    dp.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(vk->device, &dp, nullptr, &vk->pool) != VK_SUCCESS)
      return fail("vkCreateDescriptorPool");
  }

  // Model 2 texture RAM (2x2 texel blocks, 1024x512 with mip levels 1-9)
  for (int i = 0; i < 2; i++)
    if (!MakeImage(vk, vk->sheets[i], 1024, 512, kSheetLevels, VK_FORMAT_R16_UINT))
      return fail("the texture RAM images");
  if (!MakeBuffer(vk, vk->log2, sizeof(uint32_t) * 128, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
    return fail("the log2 table");
  memcpy(vk->log2.mapped, kLog2Table, sizeof(kLog2Table));   // std140 uvec4[32]: the same layout

  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(ctx->PhysicalDevice(), &props);
  const VkDeviceSize align = std::max<VkDeviceSize>(props.limits.minTexelBufferOffsetAlignment, 16);

  const VkSampler tileSampler = m_upscaleMode == UpscaleMode::Nearest ? vk->nearest : vk->linear;
  for (int s = 0; s < vk->slots; s++)
  {
    VkState::Slot &slot = vk->slot[s];
    if (!MakeBuffer(vk, slot.staging, 2 * kTileBytes + 2 * kSheetBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
      return fail("the staging buffers");
    VkDeviceSize offset = 0;
    for (int t = 0; t < 4; t++)
    {
      slot.tableOffset[t] = offset;
      offset += (kTableBytes[t] + align - 1) / align * align;
    }
    if (!MakeBuffer(vk, slot.tables, offset, VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT))
      return fail("the Model 2 table buffers");
    for (int t = 0; t < 4; t++)
    {
      VkBufferViewCreateInfo bv = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO };
      bv.buffer = slot.tables.buffer;
      bv.format = kTableFormats[t];
      bv.offset = slot.tableOffset[t];
      bv.range = kTableBytes[t];
      if (vkCreateBufferView(vk->device, &bv, nullptr, &slot.tableViews[t]) != VK_SUCCESS)
        return fail("vkCreateBufferView");
    }
    if (!MakeImage(vk, slot.back, SCREEN_WIDTH, SCREEN_HEIGHT, 1, VK_FORMAT_B8G8R8A8_UNORM) ||
        !MakeImage(vk, slot.hud, SCREEN_WIDTH, SCREEN_HEIGHT, 1, VK_FORMAT_B8G8R8A8_UNORM))
      return fail("the tilemap images");

    VkDescriptorSetLayout layouts[3] = { vk->imageSetLayout, vk->imageSetLayout, vk->m2SetLayout };
    VkDescriptorSet sets[3];
    VkDescriptorSetAllocateInfo da = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    da.descriptorPool = vk->pool;
    da.descriptorSetCount = 3;
    da.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(vk->device, &da, sets) != VK_SUCCESS)
      return fail("vkAllocateDescriptorSets");
    slot.backSet = sets[0];
    slot.hudSet = sets[1];
    slot.m2Set = sets[2];
    WriteImageSet(vk, slot.backSet, 0, tileSampler, slot.back.view);
    WriteImageSet(vk, slot.hudSet, 0, tileSampler, slot.hud.view);
    WriteImageSet(vk, slot.m2Set, 0, vk->integer, vk->sheets[0].view);
    WriteImageSet(vk, slot.m2Set, 1, vk->integer, vk->sheets[1].view);
    VkWriteDescriptorSet w[5] = {};
    for (int t = 0; t < 4; t++)
    {
      w[t].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      w[t].dstSet = slot.m2Set;
      w[t].dstBinding = uint32_t(2 + t);
      w[t].descriptorCount = 1;
      w[t].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
      w[t].pTexelBufferView = &slot.tableViews[t];
    }
    VkDescriptorBufferInfo log2Info = { vk->log2.buffer, 0, VK_WHOLE_SIZE };
    w[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w[4].dstSet = slot.m2Set;
    w[4].dstBinding = 6;
    w[4].descriptorCount = 1;
    w[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    w[4].pBufferInfo = &log2Info;
    vkUpdateDescriptorSets(vk->device, 5, w, 0, nullptr);
  }
  printf("[ps5-vk] Model 1/2 renderer: GPU, %ux%u at (%u, %u) of %ux%u, Model 2 quads %s\n", m_xPixels, m_yPixels,
         m_xOffset, m_yOffset, m_totalXPixels, m_totalYPixels, vk->quads ? "on the GPU" : "not available");
  return true;
}

void CModel1Render::VkShutdown()
{
  // The screen mustn't call us any more, and the GPU must be done with our objects
  PS5VkVideo::ClearPicture();
  m_vkFrame = nullptr;
  VkState *vk = m_vk;
  if (!vk)
    return;
  m_vk = nullptr;
  if (!vk->device)
  {
    delete vk;
    return;
  }
  vkDeviceWaitIdle(vk->device);
  for (int s = 0; s < kMaxSlots; s++)
  {
    VkState::Slot &slot = vk->slot[s];
    for (VkBufferView &v : slot.tableViews)
      if (v)
        vkDestroyBufferView(vk->device, v, nullptr);
    FreeBuffer(vk, slot.staging);
    FreeBuffer(vk, slot.tables);
    FreeBuffer(vk, slot.m2Vertices);
    FreeBuffer(vk, slot.m1Vertices);
    FreeImage(vk, slot.back);
    FreeImage(vk, slot.hud);
  }
  for (Image &img : vk->sheets)
    FreeImage(vk, img);
  FreeBuffer(vk, vk->log2);
  VkPipeline pipelines[] = { vk->imageOpaque, vk->imageBlend, vk->m1[0], vk->m1[1], vk->m2Tri[0], vk->m2Tri[1], vk->m2Quad[0], vk->m2Quad[1] };
  for (VkPipeline p : pipelines)
    if (p)
      vkDestroyPipeline(vk->device, p, nullptr);
  VkPipelineLayout layouts[] = { vk->imageLayout, vk->polyLayout, vk->m2Layout };
  for (VkPipelineLayout l : layouts)
    if (l)
      vkDestroyPipelineLayout(vk->device, l, nullptr);
  if (vk->imageSetLayout)
    vkDestroyDescriptorSetLayout(vk->device, vk->imageSetLayout, nullptr);
  if (vk->m2SetLayout)
    vkDestroyDescriptorSetLayout(vk->device, vk->m2SetLayout, nullptr);
  if (vk->pool)
    vkDestroyDescriptorPool(vk->device, vk->pool, nullptr);
  VkSampler samplers[] = { vk->nearest, vk->linear, vk->integer };
  for (VkSampler sm : samplers)
    if (sm)
      vkDestroySampler(vk->device, sm, nullptr);
  delete vk;
}

// ------------------------------------------------------------------ Model 1's polygons (as Model1Render.cpp)

void CModel1Render::AddQuad(const Model1::ScreenQuad &q, float expand)
{
  const uint32_t c = q.color;
  const uint32_t rgba = ((c >> 16) & 0xFF) | (c & 0xFF00) | ((c & 0xFF) << 16) | 0xFF000000;
  const float moire = (q.color & Model1::MOIRE) ? 1.0f : 0.0f;

  if (q.line)
  {
    float ax = q.x[q.lineA] + 0.5f, ay = q.y[q.lineA] + 0.5f;
    float bx = q.x[q.lineB] + 0.5f, by = q.y[q.lineB] + 0.5f;
    float dx = bx - ax, dy = by - ay;
    float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0.0f) || !std::isfinite(len))
      return;
    dx = dx / len * 0.5f;
    dy = dy / len * 0.5f;
    const Vertex v0 { ax - dx - dy, ay - dy + dx, rgba, moire };
    const Vertex v1 { ax - dx + dy, ay - dy - dx, rgba, moire };
    const Vertex v2 { bx + dx + dy, by + dy - dx, rgba, moire };
    const Vertex v3 { bx + dx - dy, by + dy + dx, rgba, moire };
    m_vertices.insert(m_vertices.end(), { v0, v1, v2, v0, v2, v3 });
    return;
  }

  float px[4], py[4];
  int n = 0;
  for (int i = 0; i < 4; i++)
  {
    if (!std::isfinite(q.x[i]) || !std::isfinite(q.y[i]))
      return;
    if (n && std::fabs(q.x[i] - px[n - 1]) < 1e-4f && std::fabs(q.y[i] - py[n - 1]) < 1e-4f)
      continue;
    px[n] = q.x[i];
    py[n] = q.y[i];
    n++;
  }
  if (n > 1 && std::fabs(px[n - 1] - px[0]) < 1e-4f && std::fabs(py[n - 1] - py[0]) < 1e-4f)
    n--;
  if (n < 3)
    return;

  float area = 0.0f;
  for (int i = 0; i < n; i++)
  {
    int j = (i + 1) % n;
    area += px[i] * py[j] - px[j] * py[i];
  }
  if (expand > 0.0f && std::fabs(area) > 1e-6f)
  {
    const float s = area > 0.0f ? 1.0f : -1.0f;
    float nx[4], ny[4];
    for (int i = 0; i < n; i++)
    {
      int j = (i + 1) % n;
      float dx = px[j] - px[i], dy = py[j] - py[i];
      float len = std::sqrt(dx * dx + dy * dy);
      nx[i] = len > 0.0f ? s * dy / len : 0.0f;
      ny[i] = len > 0.0f ? -s * dx / len : 0.0f;
    }
    const float maxLength = 1.5f * expand;
    float ox[4], oy[4];
    for (int i = 0; i < n; i++)
    {
      int prev = (i + n - 1) % n;
      float d = std::max(1.0f + nx[prev] * nx[i] + ny[prev] * ny[i], 1e-3f);
      float mx = expand * (nx[prev] + nx[i]) / d;
      float my = expand * (ny[prev] + ny[i]) / d;
      float len = std::sqrt(mx * mx + my * my);
      if (len > maxLength)
      {
        mx *= maxLength / len;
        my *= maxLength / len;
      }
      ox[i] = px[i] + mx;
      oy[i] = py[i] + my;
    }
    for (int i = 0; i < n; i++)
    {
      px[i] = ox[i];
      py[i] = oy[i];
    }
  }

  Vertex v[4];
  for (int i = 0; i < n; i++)
    v[i] = Vertex { px[i], py[i], rgba, moire };
  m_vertices.insert(m_vertices.end(), { v[0], v[1], v[2] });
  if (n == 4)
    m_vertices.insert(m_vertices.end(), { v[0], v[2], v[3] });
}

// ------------------------------------------------------------------ drawing

void CModel1Render::VkScene(void *commandBuffer, int phase, int slot, void *user)
{
  CModel1Render *self = static_cast<CModel1Render *>(user);
  if (!self->m_vk || !self->m_vkFrame || slot >= self->m_vk->slots)
    return;
  if (phase == 0)
    self->VkPrepare(commandBuffer, slot);
  else
    self->VkDraw(commandBuffer, slot);
}

// Before the screen's rendering: the frame's data into the slot's buffers and images
void CModel1Render::VkPrepare(void *commandBuffer, int s)
{
  VkState *vk = m_vk;
  VkState::Slot &slot = vk->slot[s];
  VkCommandBuffer cb = VkCommandBuffer(commandBuffer);
  const VideoFrame &frame = *m_vkFrame;
  const size_t pixels = size_t(SCREEN_WIDTH) * SCREEN_HEIGHT;
  uint8_t *staging = static_cast<uint8_t *>(slot.staging.mapped);

  // The tilemap layers
  vk->hasTiles = frame.back.size() >= pixels && frame.hud.size() >= pixels;
  if (vk->hasTiles)
  {
    memcpy(staging, frame.back.data(), kTileBytes);
    memcpy(staging + kTileBytes, frame.hud.data(), kTileBytes);
    Image *images[2] = { &slot.back, &slot.hud };
    for (int i = 0; i < 2; i++)
    {
      Image &img = *images[i];
      ImageBarrier(cb, img.image, 1, img.ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
      VkBufferImageCopy copy = {};
      copy.bufferOffset = VkDeviceSize(i) * kTileBytes;
      copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
      copy.imageSubresource.layerCount = 1;
      copy.imageExtent = { uint32_t(SCREEN_WIDTH), uint32_t(SCREEN_HEIGHT), 1 };
      vkCmdCopyBufferToImage(cb, slot.staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
      ImageBarrier(cb, img.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
      img.ready = true;
    }
  }

  // Model 2: the board's memory and the polygons
  vk->m2Count = 0;
  if (frame.model2 && frame.model2Memory && !frame.model2->empty())
  {
    const Model2::CVideo::Memory &memory = *frame.model2Memory;
    const std::vector<Model2::GPUVertex> &vertices = *frame.model2;
    vk->m2Quads = frame.model2Quads;

    // Texture RAM when the board wrote to it (see Model1Render.cpp's DrawModel2())
    const uint32_t *sheets[2] = { memory.textureRAM0, memory.textureRAM1 };
    for (int i = 0; i < 2; i++)
    {
      bool dirty = !memory.textureDirty || memory.textureDirty[i];
      if (!(dirty || !vk->sheetValid[i] || sheets[i] != vk->sheetRAM[i]) || !sheets[i])
        continue;
      const VkDeviceSize base = 2 * kTileBytes + VkDeviceSize(i) * kSheetBytes;
      memcpy(staging + base, sheets[i], kSheetBytes);
      Image &img = vk->sheets[i];
      ImageBarrier(cb, img.image, kSheetLevels, img.ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
      // UploadModel2Sheet(): level 0's left half is block rows 0-511, its
      // right half rows 512-1023; level n is the bottom right of the right half
      VkBufferImageCopy copies[kSheetLevels + 1] = {};
      uint32_t n = 0;
      for (uint32_t half = 0; half < 2; half++)
      {
        VkBufferImageCopy &c = copies[n++];
        c.bufferOffset = base + VkDeviceSize(half) * 512 * 512 * 2;
        c.bufferRowLength = 512;
        c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        c.imageSubresource.layerCount = 1;
        c.imageOffset = { int32_t(half * 512), 0, 0 };
        c.imageExtent = { 512, 512, 1 };
      }
      for (uint32_t level = 1; level < kSheetLevels; level++)
      {
        uint32_t w = 1024 >> level, h = std::max(1u, 512u >> level);
        VkBufferImageCopy &c = copies[n++];
        c.bufferOffset = base + (VkDeviceSize(1024 - h) * 512 + (512 - w)) * 2;
        c.bufferRowLength = 512;
        c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        c.imageSubresource.mipLevel = level;
        c.imageSubresource.layerCount = 1;
        c.imageExtent = { w, h, 1 };
      }
      vkCmdCopyBufferToImage(cb, slot.staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, copies);
      ImageBarrier(cb, img.image, kSheetLevels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
      img.ready = true;
      vk->sheetValid[i] = true;
      vk->sheetRAM[i] = sheets[i];
      if (memory.textureDirty)
        memory.textureDirty[i] = false;
    }

    // The tables (the slot's own copy: the GPU may still read the other slots')
    const void *tables[4] = { memory.lumaRAM, memory.colorXlat, memory.paletteRAM, memory.gamma };
    uint8_t *dst = static_cast<uint8_t *>(slot.tables.mapped);
    for (int t = 0; t < 4; t++)
      if (tables[t])
        memcpy(dst + slot.tableOffset[t], tables[t], kTableBytes[t]);

    const VkDeviceSize bytes = vertices.size() * sizeof(Model2::GPUVertex);
    if (slot.m2Vertices.size < bytes)
      MakeBuffer(vk, slot.m2Vertices, std::max<VkDeviceSize>(bytes * 3 / 2, 1 << 20), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    if (slot.m2Vertices.size >= bytes && vk->sheets[0].ready && vk->sheets[1].ready)
    {
      memcpy(slot.m2Vertices.mapped, vertices.data(), bytes);
      const size_t prim = vk->m2Quads ? 4 : 3;
      vk->m2Count = uint32_t(vertices.size() / prim * prim);
    }
  }

  // Model 1: the polygons below and above the HUD, a scissor rectangle per
  // viewport (Model1Render.cpp's DrawBatches(), without the stencil)
  vk->m1Draws.clear();
  m_vertices.clear();
  const Model1::Frame &geo = frame.geometry;
  const bool blend = m_transparency == Transparency::Blend;
  const double sx = double(m_xPixels) / SCREEN_WIDTH;
  const double sy = double(m_yPixels) / SCREEN_HEIGHT;
  for (int above = 0; above < 2; above++)
  {
    const std::vector<Model1::Batch> &batches = above ? geo.above : geo.below;
    for (const Model1::Batch &b : batches)
    {
      const uint32_t first = uint32_t(m_vertices.size());
      if (m_crackFill)
      {
        for (uint32_t i = 0; i < b.count; i++)
          if (!geo.quads[b.first + i].line && !(blend && (geo.quads[b.first + i].color & Model1::MOIRE)))
            AddQuad(geo.quads[b.first + i], m_edgeExpand);
        for (uint32_t i = 0; i < b.count; i++)
          AddQuad(geo.quads[b.first + i], 0.0f);
      }
      else
      {
        for (uint32_t i = 0; i < b.count; i++)
          AddQuad(geo.quads[b.first + i], m_edgeExpand);
      }
      const uint32_t count = uint32_t(m_vertices.size()) - first;
      if (!count)
        continue;
      // SetScissor() (native, inclusive) in the screen's image (y down)
      int left = int(std::lround(b.x1 * sx)), right = int(std::lround((b.x2 + 1) * sx));
      int top = int(std::lround(b.y1 * sy)), bottom = int(std::lround((b.y2 + 1) * sy));
      right = std::max(right, left);
      bottom = std::max(bottom, top);
      const int topOffset = int(m_totalYPixels) - int(m_yOffset) - int(m_yPixels);   // (m_yOffset is from the bottom)
      int x0 = int(m_xOffset) + left, y0 = topOffset + top;
      int x1 = int(m_xOffset) + right, y1 = topOffset + bottom;
      x0 = std::clamp(x0, 0, int(m_totalXPixels));
      x1 = std::clamp(x1, 0, int(m_totalXPixels));
      y0 = std::clamp(y0, 0, int(m_totalYPixels));
      y1 = std::clamp(y1, 0, int(m_totalYPixels));
      if (x1 <= x0 || y1 <= y0)
        continue;
      M1Draw d;
      d.scissor = { { x0, y0 }, { uint32_t(x1 - x0), uint32_t(y1 - y0) } };
      d.first = first;
      d.count = count;
      d.above = above != 0;
      vk->m1Draws.push_back(d);
    }
  }
  if (!m_vertices.empty())
  {
    const VkDeviceSize bytes = m_vertices.size() * sizeof(Vertex);
    if (slot.m1Vertices.size < bytes)
      MakeBuffer(vk, slot.m1Vertices, std::max<VkDeviceSize>(bytes * 3 / 2, 1 << 18), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    if (slot.m1Vertices.size >= bytes)
      memcpy(slot.m1Vertices.mapped, m_vertices.data(), bytes);
    else
      vk->m1Draws.clear();
  }
}

// Inside the screen's rendering
void CModel1Render::VkDraw(void *commandBuffer, int s)
{
  VkState *vk = m_vk;
  VkState::Slot &slot = vk->slot[s];
  VkCommandBuffer cb = VkCommandBuffer(commandBuffer);
  const float fbH = float(m_totalYPixels);

  // OpenGL's viewport (x, y from the bottom, width, height): a negative height
  // keeps OpenGL's clip space (y up)
  auto viewport = [&](int x, int y, int w, int h)
  {
    VkViewport v = { float(x), fbH - float(y), float(w), -float(h), 0.0f, 1.0f };
    vkCmdSetViewport(cb, 0, 1, &v);
  };
  VkRect2D full = { { 0, 0 }, { m_totalXPixels, m_totalYPixels } };
  vkCmdSetScissor(cb, 0, 1, &full);

  // DrawFrame()'s layout: the 4:3 area, and with wide screen the whole width for the 3D
  const bool wide = m_wideScreen;
  const int wideX = wide ? int(CellX()) : int(m_xOffset);
  const int wideW = wide ? int(CellW()) : int(m_xPixels);
  m_xMap[0] = 2.0f * float(m_xPixels) / (float(SCREEN_WIDTH) * float(wideW));
  m_xMap[1] = 2.0f * float(int(m_xOffset) - wideX) / float(wideW) - 1.0f;
  auto viewport43 = [&]() { viewport(int(m_xOffset), int(m_yOffset), int(m_xPixels), int(m_yPixels)); };
  auto viewportWide = [&]() { viewport(wideX, int(m_yOffset), wideW, int(m_yPixels)); };

  auto drawImage = [&](VkDescriptorSet set, int mode)
  {
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, mode == 1 ? vk->imageBlend : vk->imageOpaque);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk->imageLayout, 0, 1, &set, 0, nullptr);
    int32_t push[2] = { mode, int32_t(m_upscaleMode) };
    vkCmdPushConstants(cb, vk->imageLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), push);
    vkCmdDraw(cb, 4, 1, 0, 0);
  };

  PolyPush push = {};
  push.viewport[0] = float(m_xOffset);
  push.viewport[1] = float(m_yOffset);
  push.viewport[2] = float(m_xPixels);
  push.viewport[3] = float(m_yPixels);
  push.screenSize[0] = float(SCREEN_WIDTH);
  push.screenSize[1] = float(SCREEN_HEIGHT);
  push.xMap[0] = m_xMap[0];
  push.xMap[1] = m_xMap[1];
  push.fbHeight = fbH;
  push.transparency = int32_t(m_transparency);
  const int blend = m_transparency == Transparency::Blend ? 1 : 0;

  auto drawModel1 = [&](bool above)
  {
    bool bound = false;
    for (const M1Draw &d : vk->m1Draws)
    {
      if (d.above != above)
        continue;
      if (!bound)
      {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk->m1[blend]);
        vkCmdPushConstants(cb, vk->polyLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
        VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cb, 0, 1, &slot.m1Vertices.buffer, &offset);
        bound = true;
      }
      vkCmdSetScissor(cb, 0, 1, &d.scissor);
      vkCmdDraw(cb, d.count, 1, d.first, 0);
    }
    vkCmdSetScissor(cb, 0, 1, &full);
  };

  if (vk->hasTiles)
  {
    if (wide && m_wideBackground)
      viewportWide();
    else
      viewport43();
    drawImage(slot.backSet, 0);
  }
  viewportWide();
  if (vk->m2Count && (!vk->m2Quads || vk->quads))
  {
    VkPipeline pipeline = vk->m2Quads ? vk->m2Quad[blend] : vk->m2Tri[blend];
    VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    if (vk->ctx->HasGeometryShader())
      stages |= VK_SHADER_STAGE_GEOMETRY_BIT;
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk->m2Layout, 0, 1, &slot.m2Set, 0, nullptr);
    vkCmdPushConstants(cb, vk->m2Layout, stages, 0, sizeof(push), &push);
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &slot.m2Vertices.buffer, &offset);
    vkCmdDraw(cb, vk->m2Count, 1, 0, 0);
  }
  drawModel1(false);
  if (vk->hasTiles)
  {
    viewport43();
    drawImage(slot.hudSet, 1);
  }
  viewportWide();
  drawModel1(true);

  if (!vk->loggedFirst)
  {
    vk->loggedFirst = true;
    printf("[ps5-vk] Model 1/2 renderer: first GPU frame (%u Model 2 vertices%s, %zu Model 1 batches)\n", vk->m2Count,
           vk->m2Quads ? " as quads" : "", vk->m1Draws.size());
  }
}

// ------------------------------------------------------------------ CModel1Render

static float PictureAspect(unsigned xPixels, unsigned yPixels)
{
  return (xPixels && yPixels) ? float(xPixels) / float(yPixels) : 4.0f / 3.0f;
}

Result CModel1Render::Init(unsigned xOffset, unsigned yOffset, unsigned xRes, unsigned yRes, unsigned totalXRes, unsigned totalYRes, unsigned aaTarget, UpscaleMode upscaleMode)
{
  m_xOffset = xOffset;
  m_yOffset = yOffset;
  m_xPixels = xRes;
  m_yPixels = yRes;
  m_totalXPixels = totalXRes;
  m_totalYPixels = totalYRes;
  m_aaTarget = aaTarget;
  // Tilemap layer scaling as CRender2D: nearest at the native resolution
  m_upscaleMode = (m_xPixels == unsigned(SCREEN_WIDTH) && m_yPixels == unsigned(SCREEN_HEIGHT)) ? UpscaleMode::Nearest : upscaleMode;
  PS5VkVideo::SetSmooth(upscaleMode != UpscaleMode::Nearest);
  PS5VkVideo::ClearPicture();
  // The GPU renderer; if it can't be made, only the software renderer's frames are shown
  m_m2Ready = VkInit();
  m_ready = true;
  return Result::OKAY;
}

void CModel1Render::SetTransparency(Transparency mode)
{
  m_transparency = mode;
}

void CModel1Render::DrawFrame(const VideoFrame &frame)
{
  if (!frame.valid)
    return;
  if (frame.software)
  {
    // Drawn by the CPU (Model1SoftwareRender, Model2SoftwareRender): 496x384 on a 4:3 screen
    if (frame.softwareImage.size() >= size_t(SCREEN_WIDTH) * SCREEN_HEIGHT)
      PS5VkVideo::SubmitARGB(frame.softwareImage.data(), SCREEN_WIDTH, SCREEN_HEIGHT, PictureAspect(4, 3), false);
    return;
  }
  if (!m_vk)
  {
    static bool warned = false;
    if (!warned)
    {
      warned = true;
      ErrorLog("Vulkan: the Model 1/2 GPU renderer didn't start; turn the software renderer on (Model1SoftwareRender, Model2SoftwareRender).");
    }
    return;
  }
  // Recorded when the screen draws this frame (EndFrameVideo(), right after)
  m_vkFrame = &frame;
  PS5VkVideo::SubmitScene(VkScene, this);
}

// Several machines' frames as one scene: every one's data prepared, then every
// one drawn in its cell
static std::vector<CModel1Render *> s_sceneRenderers;

void CModel1Render::VkScenes(void *commandBuffer, int phase, int slot, void *)
{
  for (CModel1Render *renderer : s_sceneRenderers)
    VkScene(commandBuffer, phase, slot, renderer);
}

void CModel1Render::DrawFrames(const std::vector<CModel1Render *> &renderers, const std::vector<const VideoFrame *> &frames)
{
  s_sceneRenderers.clear();
  for (size_t i = 0; i < renderers.size() && i < frames.size(); i++)
  {
    if (!frames[i]->valid || frames[i]->software)
      continue;   // (the linked machines are drawn by the GPU only)
    renderers[i]->DrawFrame(*frames[i]);
    s_sceneRenderers.push_back(renderers[i]);
  }
  if (!s_sceneRenderers.empty())
    PS5VkVideo::SubmitScene(VkScenes, nullptr);
}

void CModel1Render::BeginFrame(void) {}
void CModel1Render::PreRenderFrame(void) {}
void CModel1Render::RenderFrameBottom(void) {}
void CModel1Render::RenderFrameTop(void) {}
void CModel1Render::EndFrame(void) {}

CModel1Render::~CModel1Render()
{
  s_sceneRenderers.erase(std::remove(s_sceneRenderers.begin(), s_sceneRenderers.end(), this), s_sceneRenderers.end());
  VkShutdown();
}
