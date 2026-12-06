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
 * Display.cpp (PS5, Vulkan build)
 *
 * See Display.h. Adapted from tattoohanz's Supermodel-PS5 Src/OSD/PS5/Display.cpp
 * (GPL-3.0-or-later): the display-plane surface on VideoOut. Here the mode is
 * the size asked for (1920x1080 by default) rather than the largest, as the
 * CPU-drawn systems and the menu are drawn at 1080p.
 */
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include "volk/volk.h"

#include "Display.h"
#include "OSD/Logger.h"

#include <cstdio>
#include <cstring>
#include <vector>

// RADV, linked statically, is the ICD; this is its entry point.
extern "C" PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char *name);

namespace
{
  struct Window
  {
    int width = 0;
    int height = 0;
    uint32_t refreshMilliHz = 0;
  };
  Window s_window;
  int s_wantWidth = 1920, s_wantHeight = 1080;
  char s_error[256] = "";
  char s_describe[512] = "";
}

void PS5DisplayWant(int width, int height)
{
  s_wantWidth = width;
  s_wantHeight = height;
}

SDL_Window *PS5DisplayWindow()
{
  return reinterpret_cast<SDL_Window *>(&s_window);
}

uint32_t PS5DisplayRefreshMilliHz()
{
  return s_window.refreshMilliHz;
}

const char *PS5DisplayDescribe()
{
  return s_describe;
}

bool PS5VulkanInitialize()
{
  volkInitializeCustom((PFN_vkGetInstanceProcAddr)vk_icdGetInstanceProcAddr);
  return vkCreateInstance != nullptr;
}

const char *PS5DisplayError()
{
  return s_error;
}

void PS5DisplayGetWindowSize(SDL_Window *window, int *w, int *h)
{
  const Window *win = reinterpret_cast<const Window *>(window);
  if (w)
    *w = win ? win->width : 0;
  if (h)
    *h = win ? win->height : 0;
}

bool PS5DisplayGetInstanceExtensions(SDL_Window *, unsigned *count, const char **names)
{
  static const char *const extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_DISPLAY_EXTENSION_NAME };
  const unsigned n = sizeof(extensions) / sizeof(extensions[0]);
  if (names)
  {
    if (*count < n)
      return false;
    for (unsigned i = 0; i < n; i++)
      names[i] = extensions[i];
  }
  *count = n;
  return true;
}

bool PS5DisplayCreateSurface(SDL_Window *window, VkInstance_T *instance, VkSurfaceKHR_T **surfaceOut)
{
  *surfaceOut = VK_NULL_HANDLE;

  // One GPU: the display belongs to the first physical device.
  uint32_t deviceCount = 0;
  vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
  if (deviceCount == 0)
  {
    snprintf(s_error, sizeof(s_error), "no Vulkan physical device");
    return false;
  }
  std::vector<VkPhysicalDevice> devices(deviceCount);
  vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());
  VkPhysicalDevice pd = devices[0];

  if (!vkGetPhysicalDeviceDisplayPropertiesKHR || !vkCreateDisplayPlaneSurfaceKHR)
  {
    snprintf(s_error, sizeof(s_error), "VK_KHR_display entry points not loaded");
    return false;
  }

  uint32_t displayCount = 0;
  vkGetPhysicalDeviceDisplayPropertiesKHR(pd, &displayCount, nullptr);
  if (displayCount == 0)
  {
    snprintf(s_error, sizeof(s_error), "the device reports no display");
    return false;
  }
  std::vector<VkDisplayPropertiesKHR> displays(displayCount);
  vkGetPhysicalDeviceDisplayPropertiesKHR(pd, &displayCount, displays.data());

  uint32_t planeCount = 0;
  vkGetPhysicalDeviceDisplayPlanePropertiesKHR(pd, &planeCount, nullptr);
  if (planeCount == 0)
  {
    snprintf(s_error, sizeof(s_error), "the device reports no display plane");
    return false;
  }
  std::vector<VkDisplayPlanePropertiesKHR> planes(planeCount);
  vkGetPhysicalDeviceDisplayPlanePropertiesKHR(pd, &planeCount, planes.data());

  // The mode of the size wanted, else the largest.
  VkDisplayKHR display = VK_NULL_HANDLE;
  VkDisplayModePropertiesKHR mode = {};
  bool exact = false;
  size_t at = 0;
  s_describe[0] = '\0';
  for (const VkDisplayPropertiesKHR &d : displays)
  {
    uint32_t modeCount = 0;
    vkGetDisplayModePropertiesKHR(pd, d.display, &modeCount, nullptr);
    std::vector<VkDisplayModePropertiesKHR> modes(modeCount);
    vkGetDisplayModePropertiesKHR(pd, d.display, &modeCount, modes.data());
    for (const VkDisplayModePropertiesKHR &m : modes)
    {
      const VkExtent2D &r = m.parameters.visibleRegion;
      const VkExtent2D &best = mode.parameters.visibleRegion;
      if (at < sizeof(s_describe) - 32)
        at += snprintf(s_describe + at, sizeof(s_describe) - at, "%s%ux%u@%.0f", at ? " " : "modes: ", r.width, r.height,
                       m.parameters.refreshRate / 1000.0);
      const bool isWanted = (int)r.width == s_wantWidth && (int)r.height == s_wantHeight;
      if (exact && !isWanted)
        continue;
      if (display == VK_NULL_HANDLE || isWanted || r.width * r.height > best.width * best.height)
      {
        display = d.display;
        mode = m;
        exact = isWanted;
      }
    }
  }
  if (display == VK_NULL_HANDLE)
  {
    snprintf(s_error, sizeof(s_error), "no display offers a mode");
    return false;
  }

  // The plane that can drive that display.
  uint32_t plane = UINT32_MAX;
  for (uint32_t i = 0; i < planeCount; i++)
  {
    if (planes[i].currentDisplay == VK_NULL_HANDLE || planes[i].currentDisplay == display)
    {
      plane = i;
      break;
    }
  }
  if (plane == UINT32_MAX)
  {
    snprintf(s_error, sizeof(s_error), "no display plane can drive the display");
    return false;
  }

  VkDisplaySurfaceCreateInfoKHR info = {};
  info.sType = VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR;
  info.displayMode = mode.displayMode;
  info.planeIndex = plane;
  info.planeStackIndex = planes[plane].currentStackIndex;
  info.transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
  info.globalAlpha = 1.0f;
  info.alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR;
  info.imageExtent = mode.parameters.visibleRegion;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkResult res = vkCreateDisplayPlaneSurfaceKHR(instance, &info, nullptr, &surface);
  if (res != VK_SUCCESS)
  {
    snprintf(s_error, sizeof(s_error), "vkCreateDisplayPlaneSurfaceKHR: %d", (int)res);
    return false;
  }

  Window *win = reinterpret_cast<Window *>(window);
  if (win)
  {
    win->width = (int)info.imageExtent.width;
    win->height = (int)info.imageExtent.height;
    win->refreshMilliHz = mode.parameters.refreshRate;
  }
  if (at < sizeof(s_describe) - 48)
    snprintf(s_describe + at, sizeof(s_describe) - at, "; using %ux%u@%.2f on plane %u", info.imageExtent.width,
             info.imageExtent.height, mode.parameters.refreshRate / 1000.0, plane);
  InfoLog("PS5 display: %s", s_describe);
  *surfaceOut = surface;
  return true;
}

#include "Diag.h"

const char *PS5DiagDumpTag()
{
  return nullptr;
}
