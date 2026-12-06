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
 * VkModel3.cpp (PS5, Vulkan build): see VkModel3.h.
 */
#include "VkModel3.h"
#include "VkPresenter.h"
#include "VkVideo.h"

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include "volk/volk.h"
#include "Graphics/Vulkan3D/VulkanContext.h"
#include "Graphics/Vulkan3D/Vulkan2D.h"
#include "Graphics/Vulkan3D/Vulkan3D.h"
#include "OSD/Logger.h"

extern void PS5Crumb(const char *msg);   // PS5Main.cpp

namespace PS5VkModel3
{

static Vulkan3D::CVulkan2D *s_render2D = nullptr;
static bool s_inFrame = false;
static double s_frameStart = 0;
static unsigned s_frames = 0;

// The menu over the finished frame: Vulkan2D opens a rendering of the
// screen's image around the call.
static void Overlay(VkCommandBuffer cmd)
{
  PS5VkVideo::DrawOverlay((void *)cmd);
}

IRender2D *CreateRender2D(const Util::Config::Node &config)
{
  auto *context = (Vulkan3D::CVulkanContext *)PS5Vk::Context();
  if (!context)
    return nullptr;
  s_render2D = new Vulkan3D::CVulkan2D(config, *context);
  s_render2D->SetOverlayPass(Overlay);
  s_frames = 0;
  PS5Crumb("Model 3: Vulkan2D made");
  return s_render2D;
}

IRender3D *CreateRender3D(const Util::Config::Node &config, const std::string &gameName, IRender2D *render2D)
{
  auto *context = (Vulkan3D::CVulkanContext *)PS5Vk::Context();
  auto *output = render2D ? dynamic_cast<Vulkan3D::CVulkan2D *>(render2D) : s_render2D;
  if (!context || !output)
    return nullptr;
  PS5Crumb("Model 3: Vulkan3D made");
  return new Vulkan3D::CVulkan3D(config, gameName, *context, *output);
}

void RenderersGone()
{
  s_render2D = nullptr;
  s_inFrame = false;
}

bool Active()
{
  return s_render2D != nullptr;
}

bool BeginFrame()
{
  auto *context = (Vulkan3D::CVulkanContext *)PS5Vk::Context();
  if (!context || !s_render2D)
    return false;
  if (s_frames < 2)
    PS5Crumb(s_frames == 0 ? "Model 3: first frame" : "Model 3: second frame");
  s_frameStart = PS5Vk::Clock();
  s_inFrame = context->BeginFrame();
  return s_inFrame;
}

void EndFrame()
{
  auto *context = (Vulkan3D::CVulkanContext *)PS5Vk::Context();
  if (!context || !s_inFrame)
    return;
  context->EndFrame();   // what Vulkan2D left in the screen's image, presented
  s_inFrame = false;
  PS5Vk::NoteFrame(s_frameStart);
  if (s_frames++ == 0)
    PS5Crumb("Model 3: first frame presented");
  PS5VkVideo::FrameShown();
}

} // namespace PS5VkModel3
