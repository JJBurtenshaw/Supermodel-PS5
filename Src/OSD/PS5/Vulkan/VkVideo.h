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
 * VkVideo.h
 *
 * PS5 (Vulkan): the screen as the emulator's front end (Src/OSD/SDL/Main.cpp)
 * and the renderers see it. A renderer hands over the frame it drew
 * (SubmitARGB: the CPU renderers of Model 1, Model 2 and System 32); Main.cpp
 * ends each frame with EndFrame(), which shows the last frame given with the
 * menu over it, if it is open.
 */
#pragma once

#include <cstdint>

namespace PS5VkVideo
{
  bool Open(bool want120);
  void Close();
  bool IsOpen();
  int ScreenWidth();
  int ScreenHeight();
  double DisplayHz();
  const char *Describe();

  // Stretch (the Stretch setting): pictures fill the screen.
  void SetStretch(bool stretch);
  // Bilinear filtering of the pictures (else nearest).
  void SetSmooth(bool smooth);

  // A frame of 0xAARRGGBB pixels, aspect = width / height as shown (4:3 for
  // one screen). The pixels are copied.
  void SubmitARGB(const uint32_t *argb, int width, int height, float aspect, bool flipY);
  // A frame drawn by the GPU (the Model 1/2 renderer): see PS5Vk::SceneFn.
  // Kept until another frame is submitted or ClearPicture().
  using SceneFn = void (*)(void *commandBuffer, int phase, int slot, void *user);
  void SubmitScene(SceneFn scene, void *user);
  // Forgets the last frame (a new game: nothing shown until it draws one).
  void ClearPicture();
  // The picture's shape on screen (width / height) as the presenter fits it,
  // 0 when it fills the screen or there's no picture (a 3D scene)
  float PictureAspect();
  // The System Multi 32: its left screen alone (true), or both side by side
  void SetMulti32LeftOnly(bool leftOnly);
  bool Multi32LeftOnly();

  // Draws over the frame (the menu); called inside the render pass with the
  // VkCommandBuffer.
  using OverlayFn = void (*)(void *commandBuffer, void *user);
  void SetOverlay(OverlayFn overlay, void *user);

  // Presents the last frame and the overlay.
  void EndFrame();

  // For Model 3's renderer (VkModel3), which draws and presents its own
  // frames: the overlay drawn into its rendering of the screen's image, and
  // the bookkeeping after each present (splash screen, stats).
  void DrawOverlay(void *commandBuffer);
  void FrameShown();

  // Dropped frames of the game being played: a frame shown more than 1.5
  // frame times (at the game's rate, hz) after the one before counts the
  // frames it should have been preceded by. Not counted while paused (the
  // menu) or across waits over half a second (loading).
  struct GameFrames
  {
    unsigned frames = 0, dropped = 0;
    double fps = 0;          // over the last second
    double worstMs = 0;      // the longest time between two frames
  };
  void BeginGameFrames(const char *name, double hz);
  void PauseGameFrames(bool paused);
  void EndGameFrames();      // logs the game's total
  GameFrames TakeGameFrames();
}
