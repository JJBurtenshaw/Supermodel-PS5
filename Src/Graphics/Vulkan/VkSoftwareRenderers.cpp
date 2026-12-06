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
 * VkSoftwareRenderers.cpp
 *
 * PS5 (Vulkan build): the renderers of Model 1, Model 2 and System 32 without
 * OpenGL. Each of those systems can draw its whole picture on the CPU
 * (Model1SoftwareRender, Model2SoftwareRender, System32SoftwareRender, turned
 * on by the Vulkan build); the classes keep their OpenGL renderers' names and
 * headers, so the emulation is unchanged, and hand the picture to the screen
 * (Src/OSD/PS5/Vulkan/VkVideo).
 *
 * Also here: what the rest of the emulator links against while their own
 * Vulkan versions are written (Model 3's 2D renderer, the Pro-1000's, the
 * supersampling pass, the crosshairs).
 */
#include "Graphics/Model1Render.h"
#include "Graphics/System32Render.h"
#include "Graphics/SuperAA.h"
#include "Graphics/FBO.h"
#include "Graphics/New3D/GLSLShader.h"
#include "OSD/PS5/Vulkan/VkVideo.h"
#include "OSD/Logger.h"

#include <cstdio>

// ------------------------------------------------------------------ GL classes kept as members

GLSLShader::GLSLShader() : uniformLoc(), attribLoc() {}
GLSLShader::~GLSLShader() {}
GLSLShader::GLSLShader(GLSLShader &&) noexcept : uniformLoc(), attribLoc() {}
GLSLShader &GLSLShader::operator=(GLSLShader &&) noexcept { return *this; }

FBO::FBO() : m_frameBufferID(0), m_textureID(0) {}

// ------------------------------------------------------------------ SuperAA (the final pass): nothing

SuperAA::SuperAA(int aaValue, CRTcolor CRTcolors) : m_aa(aaValue), m_crtcolors(CRTcolors), m_vao(0), m_width(0), m_height(0) {}
SuperAA::~SuperAA() {}
void SuperAA::Init(int width, int height) { m_width = width; m_height = height; }
void SuperAA::Draw() {}
GLuint SuperAA::GetTargetID() { return 0; }

// ------------------------------------------------------------------ Model 1 and Model 2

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
  m_upscaleMode = upscaleMode;
  m_ready = true;
  PS5VkVideo::SetSmooth(upscaleMode != UpscaleMode::Nearest);
  PS5VkVideo::ClearPicture();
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
  if (frame.software && frame.softwareImage.size() >= size_t(496) * 384)
  {
    // Model 1 and Model 2 are 496x384 on a 4:3 screen
    PS5VkVideo::SubmitARGB(frame.softwareImage.data(), 496, 384, 4.0f / 3.0f, false);
    (void)PictureAspect;
    return;
  }
  static bool warned = false;
  if (!warned)
  {
    warned = true;
    ErrorLog("Vulkan: this frame needs the OpenGL 3D renderer (turn the software renderer on)");
  }
}

void CModel1Render::BeginFrame(void) {}
void CModel1Render::PreRenderFrame(void) {}
void CModel1Render::RenderFrameBottom(void) {}
void CModel1Render::RenderFrameTop(void) {}
void CModel1Render::EndFrame(void) {}
CModel1Render::~CModel1Render() {}

// ------------------------------------------------------------------ System 32

Result CSystem32Render::Init(unsigned xOffset, unsigned yOffset, unsigned xRes, unsigned yRes, unsigned totalXRes, unsigned totalYRes, unsigned aaTarget, UpscaleMode upscaleMode)
{
  m_xOffset = xOffset;
  m_yOffset = yOffset;
  m_xPixels = xRes;
  m_yPixels = yRes;
  m_totalXPixels = totalXRes;
  m_totalYPixels = totalYRes;
  m_upscaleMode = upscaleMode;
  m_ready = true;
  PS5VkVideo::SetSmooth(upscaleMode != UpscaleMode::Nearest);
  PS5VkVideo::ClearPicture();
  return Result::OKAY;
}

void CSystem32Render::DrawFrame(const VideoFrame &frame)
{
  if (!frame.valid)
    return;
  const unsigned w = frame.softwareWidth, h = frame.softwareHeight;
  if (frame.softwareImage.size() >= size_t(w) * h && w && h)
  {
    // a 4:3 screen each (the Multi 32's two side by side)
    PS5VkVideo::SubmitARGB(frame.softwareImage.data(), int(w), int(h), frame.screens == 2 ? 8.0f / 3.0f : 4.0f / 3.0f, frame.flipY);
    return;
  }
  static bool warned = false;
  if (!warned)
  {
    warned = true;
    ErrorLog("Vulkan: this System 32 frame needs the OpenGL mixer (turn System32SoftwareRender on)");
  }
}

void CSystem32Render::BeginFrame(void) {}
void CSystem32Render::PreRenderFrame(void) {}
void CSystem32Render::RenderFrameBottom(void) {}
void CSystem32Render::RenderFrameTop(void) {}
void CSystem32Render::EndFrame(void) {}
CSystem32Render::~CSystem32Render() {}
int g_ps5Test3D = 0;   // PS5Menu.cpp (New3D.cpp in the OpenGL build)

// ------------------------------------------------------------------ Model 3 and the Pro-1000: not yet
// Main.cpp turns their games down in the Vulkan build; the emulation still
// names their 2D renderers.

#include "Graphics/Render2D.h"
#include "Graphics/Pro1000Render2D.h"

CRender2D::CRender2D(const Util::Config::Node &config) : m_config(config), m_vao(0), m_textureIDs() {}
CRender2D::~CRender2D(void) {}
Result CRender2D::Init(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, UpscaleMode) { return Result::FAIL; }
void CRender2D::BeginFrame(void) {}
void CRender2D::PreRenderFrame(void) {}
void CRender2D::RenderFrameBottom(void) {}
void CRender2D::RenderFrameTop(void) {}
void CRender2D::EndFrame(void) {}
void CRender2D::AttachRegisters(const uint32_t *) {}
void CRender2D::AttachVRAM(const uint8_t *) {}
void CRender2D::AttachDrawBuffers(std::shared_ptr<TileGenBuffer>, std::shared_ptr<TileGenBuffer>) {}
void CRender2D::WriteVRAM(unsigned, uint32_t) {}
void CRender2D::AttachPalette(const uint32_t *[2]) {}

Result CPro1000Render2D::Init(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, UpscaleMode) { return Result::FAIL; }
void CPro1000Render2D::BeginFrame(void) {}
void CPro1000Render2D::PreRenderFrame(void) {}
void CPro1000Render2D::RenderFrameBottom(void) {}
void CPro1000Render2D::RenderFrameTop(void) {}
void CPro1000Render2D::EndFrame(void) {}
void CPro1000Render2D::SetScrollRegister(uint32_t) {}
