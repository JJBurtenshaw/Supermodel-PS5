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
 * VkModel3.h (PS5, Vulkan build)
 *
 * Model 3 on the Vulkan renderer (Graphics/Vulkan3D: tattoohanz's
 * Supermodel-PS5, after Igloo-Garage's Supermodel-VK), on the presenter's
 * device (VkPresenter): kept apart from Main.cpp so that it needn't include
 * Vulkan.
 */
#pragma once

#include <string>

class IRender2D;
class IRender3D;
namespace Util { namespace Config { class Node; } }

namespace PS5VkModel3
{
  // The renderers for a Model 3 game (null when the screen isn't open). The
  // 3D renderer draws through the 2D one, which composites the frame.
  IRender2D *CreateRender2D(const Util::Config::Node &config);
  IRender3D *CreateRender3D(const Util::Config::Node &config, const std::string &gameName, IRender2D *render2D);
  // Called when the renderers are deleted (the next game, or Model 3 no more).
  void RenderersGone();

  // A Model 3 frame: true while its renderers exist.
  bool Active();
  // BeginFrameVideo/EndFrameVideo for Model 3: the frame is drawn by the
  // renderers in between; the menu (VkVideo's overlay) is drawn over it.
  bool BeginFrame();
  void EndFrame();
}
