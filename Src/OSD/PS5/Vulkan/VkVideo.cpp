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
 * VkVideo.cpp
 *
 * See VkVideo.h.
 */
#include "VkVideo.h"
#include "VkPresenter.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" int sceSystemServiceHideSplashScreen(void);
extern void PS5Crumb(const char *msg);   // PS5Main.cpp

namespace PS5VkVideo
{

static std::vector<uint32_t> s_picture;
static int s_width = 0, s_height = 0;
static float s_aspect = 4.0f / 3.0f;
static bool s_flipY = false;
static bool s_stretch = false;
static bool s_smooth = true;
static OverlayFn s_overlay = nullptr;
static void *s_overlayUser = nullptr;
static bool s_splashHidden = false;
static unsigned s_frames = 0;

static void Log(const char *fmt, ...)
{
  char line[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  printf("[ps5-vk] %s\n", line);
  fflush(stdout);
}

bool Open(bool want120)
{
  if (PS5Vk::IsOpen())
    return true;
  PS5Vk::SetLog(Log);
  PS5Vk::Options options;
  options.want120 = want120;
  char error[256] = "";
  if (!PS5Vk::Open(options, error, sizeof(error)))
  {
    Log("the screen didn't open: %s", error);
    return false;
  }
  Log("screen %dx%d at %.3f Hz", PS5Vk::ScreenWidth(), PS5Vk::ScreenHeight(), PS5Vk::DisplayHz());
  return true;
}

void Close()
{
  PS5Vk::Close();
}

bool IsOpen()
{
  return PS5Vk::IsOpen();
}

int ScreenWidth()
{
  return PS5Vk::IsOpen() ? PS5Vk::ScreenWidth() : 1920;
}

int ScreenHeight()
{
  return PS5Vk::IsOpen() ? PS5Vk::ScreenHeight() : 1080;
}

double DisplayHz()
{
  return PS5Vk::DisplayHz();
}

const char *Describe()
{
  return PS5Vk::Describe();
}

void SetStretch(bool stretch)
{
  s_stretch = stretch;
}

void SetSmooth(bool smooth)
{
  s_smooth = smooth;
}

void SubmitARGB(const uint32_t *argb, int width, int height, float aspect, bool flipY)
{
  if (!argb || width <= 0 || height <= 0)
    return;
  s_picture.assign(argb, argb + (size_t)width * height);
  s_width = width;
  s_height = height;
  s_aspect = aspect;
  s_flipY = flipY;
}

void ClearPicture()
{
  s_picture.clear();
  s_width = s_height = 0;
}

void SetOverlay(OverlayFn overlay, void *user)
{
  s_overlay = overlay;
  s_overlayUser = user;
}

void EndFrame()
{
  if (!PS5Vk::IsOpen())
    return;
  PS5Vk::Picture p;
  if (!s_picture.empty())
  {
    p.pixels = s_picture.data();
    p.width = s_width;
    p.height = s_height;
    p.pitch = s_width;
    p.argb = true;
    p.aspect = s_stretch ? 0.0f : s_aspect;
    p.smooth = s_smooth;
    p.flipY = s_flipY;
  }
  if (s_frames < 2)
    PS5Crumb(s_frames == 0 ? "video: first present" : "video: second present");
  PS5Vk::Present(p, s_overlay, s_overlayUser);
  if (s_frames == 0)
    PS5Crumb("video: first present done");
  if (!s_splashHidden)
  {
    s_splashHidden = true;
    int rc = sceSystemServiceHideSplashScreen();
    Log("first frame presented; splash screen hidden (0x%x)", (unsigned)rc);
  }
  if (++s_frames % 600 == 0)
  {
    PS5Vk::Stats s = PS5Vk::TakeStats();
    Log("%.2f presents/s, longest gap %.2f ms, waits: image %.2f ms/frame, GPU %.2f ms/frame", s.frames / s.seconds,
        s.worstGapMs, s.frames ? s.acquireMs / s.frames : 0.0, s.frames ? s.fenceMs / s.frames : 0.0);
  }
}

} // namespace PS5VkVideo
