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
#include "Graphics/Model3Split.h"
#include "OSD/Logger.h"
#include <memory>

extern void PS5Crumb(const char *msg);   // PS5Main.cpp

namespace PS5VkModel3
{

static IRender2D *s_render2D = nullptr;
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
  auto *render2D = new Vulkan3D::CVulkan2D(config, *context);
  render2D->SetOverlayPass(Overlay);
  s_render2D = render2D;
  s_frames = 0;
  PS5Crumb("Model 3: Vulkan2D made");
  return s_render2D;
}

IRender3D *CreateRender3D(const Util::Config::Node &config, const std::string &gameName, IRender2D *render2D)
{
  auto *context = (Vulkan3D::CVulkanContext *)PS5Vk::Context();
  auto *output = render2D ? dynamic_cast<Vulkan3D::CVulkan2D *>(render2D) : dynamic_cast<Vulkan3D::CVulkan2D *>(s_render2D);
  if (!context || !output)
    return nullptr;
  PS5Crumb("Model 3: Vulkan3D made");
  return new Vulkan3D::CVulkan3D(config, gameName, *context, *output);
}

namespace
{

class CVkModel3Split final: public CModel3Split
{
public:
  CVkModel3Split(const Util::Config::Node &config, const std::string &gameName, Vulkan3D::CVulkanContext &context, unsigned players, bool stretch)
    : m_cells(players), m_stretch(stretch)
  {
    std::vector<Vulkan3D::CVulkan2D *> others;
    for (Cell &cell : m_cells)
    {
      cell.render2D = std::make_unique<Vulkan3D::CVulkan2D>(config, context);
      cell.render3D = std::make_unique<Vulkan3D::CVulkan3D>(config, gameName, context, *cell.render2D);
      if (&cell != &m_cells.back())
        others.push_back(cell.render2D.get());
    }
    m_cells.back().render2D->SetOthers(others);
    m_cells.back().render2D->SetOverlayPass(Overlay);
  }

  unsigned Players() const override { return unsigned(m_cells.size()); }
  IRender2D *Cell2D(unsigned i) override { return m_cells[i].render2D.get(); }
  IRender3D *Cell3D(unsigned i) override { return m_cells[i].render3D.get(); }
  void BeginCell(unsigned) override {}
  void EndCell(unsigned) override {}

  Result Init(unsigned, unsigned, unsigned, unsigned, unsigned totalXRes, unsigned totalYRes, unsigned aaTarget, UpscaleMode upscaleMode) override
  {
    const std::vector<SplitCell> layout = SplitCell::Layout(Players(), totalXRes, totalYRes, m_stretch);
    const unsigned single = std::min(totalYRes, totalXRes * 384 / 496);
    for (size_t i = 0; i < m_cells.size(); i++)
    {
      const SplitCell &at = layout[i];
      m_cells[i].render2D->SetCell(int(at.x), int(totalYRes - at.y - at.h), at.w, at.h);
      m_cells[i].render3D->SetCell(Players(), single);
      if (Result::OKAY != m_cells[i].render2D->Init(at.picX, at.picY, at.picW, at.picH, at.w, at.h, aaTarget, upscaleMode) ||
          Result::OKAY != m_cells[i].render3D->Init(at.picX, at.picY, at.picW, at.picH, at.w, at.h, aaTarget))
        return Result::FAIL;
    }
    return Result::OKAY;
  }

private:
  struct Cell
  {
    std::unique_ptr<Vulkan3D::CVulkan2D> render2D;
    std::unique_ptr<Vulkan3D::CVulkan3D> render3D;   // (deleted first: it draws through the 2D one)
  };
  std::vector<Cell> m_cells;
  bool m_stretch;
};

} // namespace

CModel3Split *CreateSplit(const Util::Config::Node &config, const std::string &gameName, unsigned players, bool stretch)
{
  auto *context = (Vulkan3D::CVulkanContext *)PS5Vk::Context();
  if (!context)
    return nullptr;
  auto *split = new CVkModel3Split(config, gameName, *context, players, stretch);
  s_render2D = split;
  s_frames = 0;
  PS5Crumb("Model 3: split screen renderers made");
  return split;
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
