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
 * Display.h (PS5, Vulkan build)
 *
 * The TV for Graphics/Vulkan3D/VulkanContext.cpp: VideoOut through RADV's
 * VK_KHR_display. Adapted from tattoohanz's Supermodel-PS5
 * (Src/OSD/PS5/Display.cpp, GPL-3.0-or-later), whose build has no SDL; this
 * one links PacBrew's SDL2 for input and sound, so VulkanContext's SDL calls
 * (included after SDL's own headers) are routed here by name.
 */
#ifndef INCLUDED_PS5_VK_DISPLAY_H
#define INCLUDED_PS5_VK_DISPLAY_H

#include <cstdint>

struct SDL_Window;
struct VkInstance_T;
struct VkSurfaceKHR_T;

// The mode wanted (the size; its refresh is the TV's: RADV switches the
// output to 119.88 Hz itself when param.json and the TV allow it).
void PS5DisplayWant(int width, int height);

// The window handle to give CVulkanContext::InitDevice.
SDL_Window *PS5DisplayWindow();

// The display mode's refresh rate in millihertz, 0 before the surface exists.
uint32_t PS5DisplayRefreshMilliHz();

// The modes offered and the one taken, for the log.
const char *PS5DisplayDescribe();

// Loads Vulkan from the statically linked RADV (there is no loader to open).
bool PS5VulkanInitialize();

bool PS5DisplayGetInstanceExtensions(SDL_Window *window, unsigned *count, const char **names);
bool PS5DisplayCreateSurface(SDL_Window *window, VkInstance_T *instance, VkSurfaceKHR_T **surface);
void PS5DisplayGetWindowSize(SDL_Window *window, int *w, int *h);
const char *PS5DisplayError();

#define SDL_Vulkan_GetInstanceExtensions(w, c, n) PS5DisplayGetInstanceExtensions((w), (c), (n))
#define SDL_Vulkan_CreateSurface(w, i, s) PS5DisplayCreateSurface((w), (i), (s))
#define SDL_GetWindowSize(w, x, y) PS5DisplayGetWindowSize((w), (x), (y))
#define SDL_GetError() PS5DisplayError()

#endif  // INCLUDED_PS5_VK_DISPLAY_H
