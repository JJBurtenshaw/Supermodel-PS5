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
#include <deque>
#include <string>
#include <mutex>
#include <thread>

extern "C" bool g_ps5PerfLog;   // Main.cpp: the presents line every 10 s only with PerfLog
#include <condition_variable>
#include <chrono>
#include <algorithm>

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
static SceneFn s_scene = nullptr;
static void *s_sceneUser = nullptr;
static bool s_splashHidden = false;
static unsigned s_frames = 0;

static double s_measuredHz = 0;   // the refresh the screen was timed at (0: not timed)

// Lines are written by a thread of their own, so a slow write to /data never
// holds up a frame. Until the screen is open (and at Close), they're written
// at once.
static std::mutex s_logLock;
static std::condition_variable s_logWake;
static std::deque<std::string> s_logQueue;
static bool s_logThreadStarted = false;
static bool s_logAsync = false;

static void LogThread()
{
  std::unique_lock<std::mutex> lock(s_logLock);
  for (;;)
  {
    s_logWake.wait(lock, [] { return !s_logQueue.empty(); });
    std::string line = std::move(s_logQueue.front());
    s_logQueue.pop_front();
    lock.unlock();
    fputs(line.c_str(), stdout);
    lock.lock();
  }
}

static void Log(const char *fmt, ...)
{
  char line[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  if (!s_logAsync)
  {
    printf("[ps5-vk] %s\n", line);
    fflush(stdout);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(s_logLock);
    s_logQueue.emplace_back(std::string("[ps5-vk] ") + line + "\n");
  }
  s_logWake.notify_one();
}

// Text written to stderr by the driver (PS5VkShims.c's fprintf wrap): RADV
// prints a submission summary every 10 s from inside vkQueueSubmit, and that
// write cost ~80 ms of the frame. Queued here, it costs a copy.
extern "C" bool PS5VkQueueText(const char *text)
{
  if (!s_logAsync)
    return false;
  {
    std::lock_guard<std::mutex> lock(s_logLock);
    if (s_logQueue.size() > 256)
      return true;   // dropped rather than held up
    s_logQueue.emplace_back(text);
  }
  s_logWake.notify_one();
  return true;
}

static double NowSeconds()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The mode list says 59.94 Hz even when RADV has switched the output to
// 119.88 Hz (it does that when param.json's attribute3 has 0x40 and the TV
// offers it), so the refresh is timed: blank frames presented back to back
// (FIFO) come one a vblank.
static void MeasureRefresh()
{
  PS5Vk::Picture blank;
  std::vector<double> gaps;
  double last = 0;
  for (int i = 0; i < 16; i++)
  {
    if (!PS5Vk::Present(blank))
      return;
    double now = NowSeconds();
    if (i >= 6)   // after the swapchain's images have filled
      gaps.push_back(now - last);
    last = now;
  }
  std::sort(gaps.begin(), gaps.end());
  double median = gaps[gaps.size() / 2];
  if (median <= 0)
    return;
  double hz = 1.0 / median;
  s_measuredHz = hz > 100.0 ? 119.880 : hz > 52.0 ? 59.940 : hz;
  Log("refresh timed at %.2f Hz (median vblank %.3f ms): %.3f Hz output%s", hz, median * 1000.0, s_measuredHz,
      s_measuredHz > 100.0 && PS5Vk::DisplayHz() < 100.0 ? " (the mode list says 59.94; RADV set 119.88)" : "");
  PS5Vk::TakeStats();   // these frames don't count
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
  MeasureRefresh();
  Log("screen %dx%d at %.3f Hz", PS5Vk::ScreenWidth(), PS5Vk::ScreenHeight(), DisplayHz());
  if (!s_logThreadStarted)
  {
    s_logThreadStarted = true;
    std::thread(LogThread).detach();
  }
  s_logAsync = true;
  return true;
}

void Close()
{
  s_logAsync = false;
  s_measuredHz = 0;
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
  return s_measuredHz > 0 ? s_measuredHz : PS5Vk::DisplayHz();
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
  s_scene = nullptr;
  s_picture.assign(argb, argb + (size_t)width * height);
  s_width = width;
  s_height = height;
  s_aspect = aspect;
  s_flipY = flipY;
}

static bool s_multi32Left = false;

void SetMulti32LeftOnly(bool leftOnly)
{
  s_multi32Left = leftOnly;
}

bool Multi32LeftOnly()
{
  return s_multi32Left;
}

float PictureAspect()
{
  return !s_picture.empty() && !s_stretch ? s_aspect : 0.0f;
}

void SubmitScene(SceneFn scene, void *user)
{
  s_scene = scene;
  s_sceneUser = user;
  if (scene)
    s_picture.clear();
}

void ClearPicture()
{
  s_scene = nullptr;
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
  if (s_scene)
  {
    p.scene = s_scene;
    p.sceneUser = s_sceneUser;
  }
  if (s_frames < 2)
    PS5Crumb(s_frames == 0 ? "video: first present" : "video: second present");
  PS5Vk::Present(p, s_overlay, s_overlayUser);
  if (s_frames == 0)
    PS5Crumb("video: first present done");
  FrameShown();
}

void DrawOverlay(void *commandBuffer)
{
  if (s_overlay)
    s_overlay(commandBuffer, s_overlayUser);
}

static struct
{
  char name[64] = "";
  double period = 0;       // 0: no game
  bool paused = false;
  double last = 0;         // when the last frame was shown (0: start again)
  GameFrames total;
  unsigned windowDropped = 0;   // since the last 10 s stats line
  double fpsSince = 0;
  unsigned fpsFrames = 0;
} s_game;

void BeginGameFrames(const char *name, double hz)
{
  s_game = {};
  snprintf(s_game.name, sizeof(s_game.name), "%s", name ? name : "");
  s_game.period = hz > 1.0 ? 1.0 / hz : 0.0;
}

void PauseGameFrames(bool paused)
{
  if (paused != s_game.paused)
    s_game.last = 0;
  s_game.paused = paused;
}

void EndGameFrames()
{
  if (s_game.period > 0 && s_game.total.frames)
    Log("%s: %u frames, %u dropped, longest time between frames %.1f ms", s_game.name, s_game.total.frames,
        s_game.total.dropped, s_game.total.worstMs);
  s_game = {};
}

GameFrames TakeGameFrames()
{
  return s_game.total;
}

static void CountGameFrame()
{
  if (s_game.period <= 0)
    return;
  const double now = NowSeconds();
  if (!s_game.fpsSince)
    s_game.fpsSince = now;
  s_game.fpsFrames++;
  if (now - s_game.fpsSince >= 1.0)
  {
    s_game.total.fps = s_game.fpsFrames / (now - s_game.fpsSince);
    s_game.fpsSince = now;
    s_game.fpsFrames = 0;
  }
  if (s_game.paused)
    return;
  if (s_game.last > 0)
  {
    const double gap = now - s_game.last;
    if (gap < 0.5)
    {
      s_game.total.frames++;
      if (gap * 1000.0 > s_game.total.worstMs)
        s_game.total.worstMs = gap * 1000.0;
      if (gap > 1.5 * s_game.period)
      {
        const unsigned missed = (unsigned)(gap / s_game.period + 0.5) - 1;
        s_game.total.dropped += missed;
        s_game.windowDropped += missed;
      }
    }
  }
  s_game.last = now;
}

void FrameShown()
{
  CountGameFrame();
  if (!s_splashHidden)
  {
    s_splashHidden = true;
    int rc = sceSystemServiceHideSplashScreen();
    Log("first frame presented; splash screen hidden (0x%x)", (unsigned)rc);
  }
  if (++s_frames % 600 == 0)
  {
    PS5Vk::Stats s = PS5Vk::TakeStats();
    if (g_ps5PerfLog)
    Log("%.2f presents/s, longest gap %.2f ms (before present %u of %u), longest present %.2f ms, waits: image %.2f ms/frame, GPU %.2f ms/frame",
        s.frames / s.seconds, s.worstGapMs, s.worstGapFrame, s.frames, s.worstPresentMs,
        s.frames ? s.acquireMs / s.frames : 0.0, s.frames ? s.fenceMs / s.frames : 0.0);
    if (s_game.period > 0)
    {
      Log("%s: %u dropped frames in the last %u (%u in %u since the game started)", s_game.name, s_game.windowDropped,
          s.frames, s_game.total.dropped, s_game.total.frames);
      s_game.windowDropped = 0;
    }
    if (s.worstPresentMs > 40.0)
    {
      char at[160] = "";
      size_t n = 0;
      for (unsigned i = 0; i < s.slowCount && n < sizeof(at) - 12; i++)
        n += snprintf(at + n, sizeof(at) - n, "%s%.2f", i ? ", " : "", s.slowAt[i]);
      Log("slow present: longest fence %.2f, acquire %.2f, upload %.2f, record %.2f, submit %.2f, present %.2f ms; at %s s",
          s.phaseWorstMs[0], s.phaseWorstMs[1], s.phaseWorstMs[2], s.phaseWorstMs[3], s.phaseWorstMs[4], s.phaseWorstMs[5], at);
    }
  }
}

} // namespace PS5VkVideo
