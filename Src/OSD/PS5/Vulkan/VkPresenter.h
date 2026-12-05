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
 * VkPresenter.h
 *
 * PS5 (Vulkan): the screen. RADV, linked into the title, presents through
 * VK_KHR_display on VideoOut: a display-plane surface on the TV and a FIFO
 * swapchain. The design (mode choice, 60/120 Hz, the VRR package, pacing by
 * the game's own clock because presents on the PS5 don't wait for a refresh)
 * follows JJBurtenshaw's StubStation-PS5 (src/platform/vk/vk_present.c,
 * src/main.c), GPL-3.0-or-later.
 *
 * A frame is given as pixels drawn by the CPU (Model 2, System 32, the bring-up
 * test) and is drawn fitted to the screen with a small textured-quad pipeline.
 * The Vulkan renderers (Model 3, Model 1) will draw into an image of their own
 * on the same device (Device()) and hand it over the same way.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace PS5Vk
{
  struct Options
  {
    bool want120 = false;   // a 120 Hz mode when the TV and the package offer one
    int width = 1920;       // the mode size wanted (the TV's own when none matches)
    int height = 1080;
  };

  struct Stats
  {
    unsigned frames = 0;        // presents since the last call
    double seconds = 0;         // time those took
    double worstGapMs = 0;      // longest time between two presents
    double acquireMs = 0;       // time spent waiting for a swapchain image
    double fenceMs = 0;         // time spent waiting for the GPU (frames in flight)
  };

  using LogFn = void (*)(const char *fmt, ...);

  void SetLog(LogFn log);
  bool Open(const Options &options, char *error, size_t size);
  void Close();
  bool IsOpen();

  // Pixels as R, G, B, A bytes (the order Supermodel's CPU renderers write
  // with GL_RGBA / GL_UNSIGNED_BYTE), pitch in pixels. aspect: width over
  // height of the picture as shown (0: fill the screen). smooth: bilinear.
  bool PresentRGBA(const uint32_t *pixels, int width, int height, int pitch, float aspect, bool smooth);

  double DisplayHz();
  int ScreenWidth();
  int ScreenHeight();
  const char *Describe();   // the mode in use and the modes offered
  Stats TakeStats();
}
