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
 * VkBringUp.cpp
 *
 * The first Vulkan test title for the PS5 port: no emulation yet. It proves
 * that the linked RADV driver starts in a Supermodel title, shows which display
 * modes the console offers (60 and 120 Hz), and draws a pacing pattern the way
 * the Model 2 and System 32 renderers will hand over their frames (CPU pixels,
 * Model 3's 496x384, through Src/OSD/PS5/Vulkan/VkPresenter).
 *
 * The log is /data/supermodel/Log/vulkan-bringup.txt.
 *
 * DualSense:
 *   Cross    the pattern's clock: 57.52 Hz (Model 3 and Model 2), 60 Hz
 *            (System 32), the screen's own rate (no clock)
 *   Square   60 Hz mode <-> 120 Hz mode (the screen is opened again)
 *   Triangle the picture smoothed or sharp
 *   Options or Circle: quit (it also quits by itself after 3 minutes)
 */
#include "OSD/PS5/Vulkan/VkPresenter.h"

#include <SDL.h>

#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" int sceSystemServiceLoadExec(const char *path, char *const *args);
extern "C" int sceSystemServiceHideSplashScreen(void);
extern "C" int sceKernelUsleep(unsigned int microseconds);

// RADV's disk cache compares the real and effective IDs (linked with --wrap).
extern "C" uid_t __wrap_geteuid(void) { return getuid(); }
extern "C" gid_t __wrap_getegid(void) { return getgid(); }

static const char *kRoot = "/data/supermodel";
static const char *kLog = "/data/supermodel/Log/vulkan-bringup.txt";

static double s_start;

static double Now()
{
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void Log(const char *fmt, ...)
{
  char line[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  fprintf(stderr, "[%8.3f] %s\n", Now() - s_start, line);
}

[[noreturn]] static void Quit()
{
  Log("bring-up: quitting");
  fflush(stderr);
  sceSystemServiceLoadExec("exit", nullptr);
  for (;;)
    sleep(1);
}

// ------------------------------------------------------------------ pattern

static const int W = 496, H = 384;
static uint32_t s_pixels[W * H];

static inline uint32_t RGBA(int r, int g, int b)
{
  return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xff000000u;
}

static void Rect(int x, int y, int w, int h, uint32_t c)
{
  for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
    for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++)
      s_pixels[j * W + i] = c;
}

// A 3x5 font: digits, '.', ' ', 'H', 'Z' and 'X'.
static const char *Glyph(char c)
{
  switch (c)
  {
  case '0': return "111101101101111";
  case '1': return "010110010010111";
  case '2': return "111001111100111";
  case '3': return "111001111001111";
  case '4': return "101101111001001";
  case '5': return "111100111001111";
  case '6': return "111100111101111";
  case '7': return "111001001001001";
  case '8': return "111101111101111";
  case '9': return "111101111001111";
  case '.': return "000000000000010";
  case 'H': return "101101111101101";
  case 'Z': return "111001010100111";
  case 'X': return "101101010101101";
  case '-': return "000000111000000";
  default:  return "000000000000000";
  }
}

static void Text(int x, int y, int scale, uint32_t c, const char *s)
{
  for (; *s; s++, x += 4 * scale)
  {
    const char *g = Glyph(*s);
    for (int j = 0; j < 5; j++)
      for (int i = 0; i < 3; i++)
        if (g[j * 3 + i] == '1')
          Rect(x + i * scale, y + j * scale, scale, scale, c);
  }
}

static void DrawPattern(unsigned frame, double t, double clockHz, double screenHz)
{
  Rect(0, 0, W, H, RGBA(24, 24, 32));
  // Colour bars.
  static const uint32_t bars[] = { RGBA(192, 192, 192), RGBA(192, 192, 0), RGBA(0, 192, 192), RGBA(0, 192, 0),
                                   RGBA(192, 0, 192), RGBA(192, 0, 0), RGBA(0, 0, 192), RGBA(16, 16, 16) };
  for (int i = 0; i < 8; i++)
    Rect(i * W / 8, 0, W / 8 + 1, 96, bars[i]);
  // Eight boxes, one lit a frame: none skipped, none twice when pacing is right.
  for (int i = 0; i < 8; i++)
    Rect(24 + i * 56, 120, 48, 48, (frame % 8) == (unsigned)i ? RGBA(255, 255, 255) : RGBA(60, 60, 70));
  // A bar sweeping at a steady speed (one width a second and a half).
  double phase = fmod(t / 1.5, 1.0);
  Rect((int)(phase * (W - 16)), 184, 16, 64, RGBA(255, 200, 40));
  // The clock's rate (0 when following the screen) and the screen's.
  char text[32];
  snprintf(text, sizeof(text), "%.2f", clockHz);
  Text(24, 272, 6, RGBA(120, 220, 255), clockHz > 0 ? text : "-");
  snprintf(text, sizeof(text), "%.2f HZ", screenHz);
  Text(24, 320, 6, RGBA(255, 255, 255), text);
  // Edges: a one-pixel white frame shows the picture isn't cropped.
  Rect(0, 0, W, 1, RGBA(255, 255, 255));
  Rect(0, H - 1, W, 1, RGBA(255, 255, 255));
  Rect(0, 0, 1, H, RGBA(255, 255, 255));
  Rect(W - 1, 0, 1, H, RGBA(255, 255, 255));
}

// ------------------------------------------------------------------ main

static unsigned ReadAttribute3()
{
  FILE *f = fopen("/app0/sce_sys/param.json", "r");
  if (!f)
    return 0;
  char buf[8192];
  size_t n = fread(buf, 1, sizeof(buf) - 1, f);
  fclose(f);
  buf[n] = 0;
  const char *p = strstr(buf, "\"attribute3\"");
  if (!p)
    return 0;
  p = strchr(p, ':');
  return p ? (unsigned)strtoul(p + 1, nullptr, 10) : 0;
}

// imports.txt (build-vk.sh): each import's GOT slot, counted from where the
// eboot is loaded, which the marker's own line gives. A slot still 0 is an
// import the console didn't bind.
extern "C" { volatile uint64_t supermodel_import_marker = 0x5375706572ULL; }

static void ReportUnresolvedImports()
{
  FILE *f = fopen("/app0/imports.txt", "r");
  if (!f)
  {
    Log("bring-up: can't read /app0/imports.txt (errno %d)", errno);
    return;
  }
  char name[160];
  unsigned long offset;
  int checked = 0, missing = 0;
  if (fscanf(f, "%lx %159s", &offset, name) != 2 || strcmp(name, "@marker") != 0)
  {
    Log("bring-up: imports.txt has no marker line");
    fclose(f);
    return;
  }
  const uint64_t base = (uint64_t)(uintptr_t)&supermodel_import_marker - offset;
  Log("bring-up: loaded at 0x%llx", (unsigned long long)base);
  while (fscanf(f, "%lx %159s", &offset, name) == 2)
  {
    checked++;
    if (*(const volatile uint64_t *)(base + offset) == 0)
    {
      missing++;
      Log("bring-up: unresolved import: %s", name);
    }
  }
  fclose(f);
  Log("bring-up: %d of %d imports unresolved", missing, checked);
}

static bool OpenScreen(bool want120)
{
  PS5Vk::Options options;
  options.want120 = want120;
  char error[256] = "";
  if (!PS5Vk::Open(options, error, sizeof(error)))
  {
    Log("bring-up: the screen didn't open: %s", error);
    return false;
  }
  Log("bring-up: screen %dx%d at %.3f Hz (asked for %s)", PS5Vk::ScreenWidth(), PS5Vk::ScreenHeight(), PS5Vk::DisplayHz(),
      want120 ? "120 Hz" : "60 Hz");
  return true;
}

int main(int argc, char **argv)
{
  (void)argc;
  (void)argv;
  s_start = Now();
  mkdir(kRoot, 0777);
  mkdir("/data/supermodel/Log", 0777);
  mkdir("/data/supermodel/cache", 0777);
  if (freopen(kLog, "w", stderr))
  {
    static char buf[8192];
    setvbuf(stderr, buf, _IOLBF, sizeof(buf));
  }
  Log("Supermodel PS5 Vulkan bring-up (" SUPERMODEL_VK_VERSION ")");
  unsigned attribute3 = ReadAttribute3();
  Log("bring-up: package attribute3 %u (0x%x)%s", attribute3, attribute3,
      (attribute3 & 0xc0000u) == 0x80000u   ? ": StubStation's VRR package (0x80000)"
      : (attribute3 & 0x40000u)             ? ": the OpenGL build's 120 Hz + VRR (0x40040)"
      : (attribute3 & 0x40u)                ? ": 120 Hz"
                                            : "");
  ReportUnresolvedImports();
  // Mesa's shader cache next to Supermodel's data.
  setenv("MESA_SHADER_CACHE_DIR", "/data/supermodel/cache", 1);

  if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0)
    Log("bring-up: SDL game controllers: %s", SDL_GetError());
  int pads = SDL_NumJoysticks();
  SDL_GameController *pad = nullptr;
  for (int i = 0; i < pads && !pad; i++)
    if (SDL_IsGameController(i))
      pad = SDL_GameControllerOpen(i);
  Log("bring-up: %d controller(s), %s", pads, pad ? SDL_GameControllerName(pad) : "none opened");

  PS5Vk::SetLog(Log);

  bool want120 = false;
  if (!OpenScreen(want120))
    Quit();

  static const double kClocks[] = { 57.524, 60.0, 0.0 };  // Model 3/2, System 32, the screen's own
  int clock = 0;
  bool smooth = true;
  unsigned frame = 0;
  bool splashHidden = false;
  double due = Now();
  double lastReport = Now();
  double lateCount = 0;
  bool held[SDL_CONTROLLER_BUTTON_MAX] = {};

  for (;;)
  {
    // Buttons (pressed, not held).
    SDL_GameControllerUpdate();
    bool pressed[SDL_CONTROLLER_BUTTON_MAX] = {};
    if (pad)
      for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++)
      {
        bool down = SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)b) != 0;
        pressed[b] = down && !held[b];
        held[b] = down;
      }
    SDL_Event e;
    while (SDL_PollEvent(&e))
      if (e.type == SDL_CONTROLLERDEVICEADDED && !pad)
      {
        pad = SDL_GameControllerOpen(e.cdevice.which);
        Log("bring-up: controller added: %s", pad ? SDL_GameControllerName(pad) : SDL_GetError());
      }
    if (pressed[SDL_CONTROLLER_BUTTON_START] || pressed[SDL_CONTROLLER_BUTTON_B] || Now() - s_start > 180.0)
      Quit();
    if (pressed[SDL_CONTROLLER_BUTTON_A])
    {
      clock = (clock + 1) % 3;
      Log("bring-up: clock %s", kClocks[clock] > 0 ? "on" : "off (the screen paces it)");
      due = Now();
    }
    if (pressed[SDL_CONTROLLER_BUTTON_Y])
    {
      smooth = !smooth;
      Log("bring-up: picture %s", smooth ? "smoothed" : "sharp");
    }
    if (pressed[SDL_CONTROLLER_BUTTON_X])
    {
      want120 = !want120;
      PS5Vk::Close();
      if (!OpenScreen(want120))
      {
        want120 = !want120;
        if (!OpenScreen(want120))
          Quit();
      }
      due = Now();
    }

    // The game's own clock: wait for the frame's time (the last millisecond
    // awake, as a sleep can run long). Presents on the PS5 don't wait for a
    // refresh (StubStation's finding), so without the clock this runs free.
    double hz = kClocks[clock];
    if (hz > 0)
    {
      double period = 1.0 / hz;
      double now = Now();
      if (due < now - 3 * period)
        due = now;  // fell far behind: start again
      if (due > now)
      {
        double left = due - now;
        if (left > 0.0015)
          sceKernelUsleep((unsigned)((left - 0.001) * 1e6));
        while (Now() < due)
          ;
      }
      else
        lateCount++;
      due += period;
    }

    DrawPattern(frame, Now() - s_start, hz, PS5Vk::DisplayHz());
    if (!PS5Vk::PresentRGBA(s_pixels, W, H, W, 4.0f / 3.0f, smooth))
    {
      Log("bring-up: present failed, stopping");
      Quit();
    }
    frame++;
    if (!splashHidden)
    {
      splashHidden = true;
      int rc = sceSystemServiceHideSplashScreen();
      Log("bring-up: first frame presented %.3f s after start; splash hidden (0x%x)", Now() - s_start, (unsigned)rc);
    }

    if (Now() - lastReport >= 2.0)
    {
      PS5Vk::Stats s = PS5Vk::TakeStats();
      Log("pacing: %.2f presents/s (clock %.3f Hz, mode %.3f Hz), longest gap %.2f ms, waits: image %.2f ms/frame, "
          "GPU %.2f ms/frame, late frames %.0f",
          s.frames / s.seconds, hz, PS5Vk::DisplayHz(), s.worstGapMs, s.frames ? s.acquireMs / s.frames : 0.0,
          s.frames ? s.fenceMs / s.frames : 0.0, lateCount);
      lateCount = 0;
      lastReport = Now();
    }
  }
}
