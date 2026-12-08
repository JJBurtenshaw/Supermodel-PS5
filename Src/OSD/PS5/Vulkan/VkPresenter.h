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

#include <string>
#include <vector>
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
    double worstPresentMs = 0;  // longest single Present() call
    unsigned worstGapFrame = 0; // which present (counted from the last call) followed the longest gap
    double phaseWorstMs[6] = {}; // longest fence wait, acquire, upload, record, submit, present
    double slowAt[8] = {};      // seconds since the screen opened of the presents over 40 ms (the last 8)
    unsigned slowCount = 0;
  };

  using LogFn = void (*)(const char *fmt, ...);

  void SetLog(LogFn log);
  bool Open(const Options &options, char *error, size_t size);
  void Close();
  bool IsOpen();

  // A picture drawn by the GPU (the Model 1/2 renderer, VkModel1Render.cpp)
  // into the screen's image, called twice a frame with the VkCommandBuffer:
  // phase 0 before the screen's rendering begins (uploads, barriers), phase 1
  // inside it (the draws; the screen's image is the only colour attachment,
  // in ScreenFormat(), cleared to black). slot: the frame in flight
  // (0..FramesInFlight()-1), whose earlier use the GPU has finished.
  using SceneFn = void (*)(void *commandBuffer, int phase, int slot, void *user);
  int FramesInFlight();
  int ScreenFormat();   // VkFormat

  // A picture drawn by the CPU.
  struct Picture
  {
    const uint32_t *pixels = nullptr;  // none: the screen is cleared (the overlay alone)
    int width = 0, height = 0, pitch = 0;  // pitch in pixels
    bool argb = false;     // 0xAARRGGBB words (Supermodel's software renderers); else R, G, B, A bytes
    float aspect = 0;      // width over height as shown (0: fill the screen)
    bool smooth = true;    // bilinear (else nearest)
    bool flipY = false;    // upside down
    SceneFn scene = nullptr;   // instead of pixels: drawn by the GPU
    void *sceneUser = nullptr;
  };


  // Drawn after the picture, in the same render pass (the menu: Dear ImGui).
  using OverlayFn = void (*)(void *commandBuffer, void *user);

  bool Present(const Picture &picture, OverlayFn overlay = nullptr, void *user = nullptr);

  // Pixels as R, G, B, A bytes, pitch in pixels. aspect: width over height of
  // the picture as shown (0: fill the screen). smooth: bilinear.
  bool PresentRGBA(const uint32_t *pixels, int width, int height, int pitch, float aspect, bool smooth);

  // For Dear ImGui's Vulkan backend and the renderers to come: the objects
  // (VkInstance, VkPhysicalDevice, VkDevice, VkQueue, VkRenderPass as void*).
  struct Handles
  {
    void *instance = nullptr, *gpu = nullptr, *device = nullptr, *queue = nullptr;
    void *renderPass = nullptr;   // null: dynamic rendering, to colorFormat
    uint32_t queueFamily = 0, imageCount = 0;
    int colorFormat = 0;          // VkFormat of the screen's images
  };
  Handles GetHandles();
  void *GetInstanceProcAddr();   // PFN_vkGetInstanceProcAddr

  // A texture for the overlay (R, G, B, A bytes), uploaded at once: its image
  // view and sampler (VkImageView, VkSampler as void*), freed by FreeTexture.
  struct Texture
  {
    void *view = nullptr, *sampler = nullptr;
    void *image = nullptr, *memory = nullptr;
    int width = 0, height = 0;
  };
  bool CreateTexture(const uint8_t *rgba, int width, int height, Texture *out);
  void FreeTexture(Texture *texture);

  double DisplayHz();
  int ScreenWidth();
  int ScreenHeight();
  const char *Describe();   // the mode in use and the modes offered
  Stats TakeStats();

  // The Vulkan device and swapchain the Model 3 renderer (Graphics/Vulkan3D)
  // draws with: a Vulkan3D::CVulkanContext, null when closed or in the
  // bring-up test's own presenter.
  void *Context();

  // Saves the screen's next drawn frame as a PNG at path (on a worker thread).
  // False when the screen isn't open or its images can't be read back.
  bool RequestScreenshot(const std::string &path);

  // The picture on screen for a menu drawn over it: the next frame drawn is
  // kept, and TakeGrab gives it (R, G, B, A bytes) once it has been drawn.
  void RequestGrab();
  bool TakeGrab(std::vector<uint8_t> &rgba, int &width, int &height);
  // Where the CPU picture (the System 32's, the Model 1 and 2 software
  // renderers') was drawn in that kept frame, in its pixels; false for a scene.
  bool GrabPictureRect(int &x, int &y, int &w, int &h);

  // A frame the Model 3 renderer drew and presented (its BeginFrame was at
  // startedAt, a Clock() time): counted in TakeStats().
  void NoteFrame(double startedAt);
  double Clock();
}
