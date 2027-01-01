/**
 ** Supermodel
 ** A Sega Model Series Arcade Emulator.
 ** Copyright 2003-2026 The Supermodel Team
 **
 ** This file is part of Supermodel.
 **
 ** Supermodel is free software: you can redistribute it and/or modify it under
 ** the terms of the GNU General Public License as published by the Free
 ** Software Foundation, either version 3 of the License, or (at your option)
 ** any later version.
 **
 ** Supermodel is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 ** more details.
 **
 ** You should have received a copy of the GNU General Public License along
 ** with Supermodel.  If not, see <http://www.gnu.org/licenses/>.
 **/

/*
 * Main.cpp
 *
 * Main program driver for the SDL port.
 *
 * Bugs and Issues to Address
 * --------------------------
 * - -gfx-state crashes when ENABLE_DEBUGGER is also enabled:
 *
 *    #0  0x00007ff6586392a0 in CSoundBoard::GetDSB (this=0x1128) at Src/Model3/SoundBoard.cpp:552
 *    #1  0x00007ff6587072cf in Debugger::CSupermodelDebugger::CreateDSBCPUDebug (model3=0x0) at Src/Debugger/SupermodelDebugger.cpp:269
 *    #2  0x00007ff6587076e9 in Debugger::CSupermodelDebugger::AddCPUs (this=0x185da75df40) at Src/Debugger/SupermodelDebugger.cpp:361
 *    #3  0x00007ff6586f91a6 in Debugger::CDebugger::Attach (this=0x185da75df40) at Src/Debugger/Debugger.cpp:263
 *    #4  0x00007ff658705312 in Debugger::CConsoleDebugger::Attach (this=0x185da75df40) at Src/Debugger/ConsoleDebugger.cpp:2707
 *    #5  0x00007ff65862c6fc in Supermodel (game=..., rom_set=0x6cc8dff0e0, Model3=0x185da7598d0, Inputs=0x185da752590, Outputs=0x0, Debugger=std::shared_ptr<Debugger::CDebugger> (use count 3, weak count 0) = {...})
 *        at Src/OSD/SDL/Main.cpp:978
 *    #6  0x00007ff658634ba3 in SDL_main (argc=3, argv=0x185da4e68a0) at Src/OSD/SDL/Main.cpp:2056
 *    #7  0x00007ff658720141 in main_getcmdline ()
 *    #8  0x00007ff6585b13b1 in __tmainCRTStartup () at C:/M/mingw-w64-crt-git/src/mingw-w64/mingw-w64-crt/crt/crtexe.c:321
 *    #9  0x00007ff6585b14e6 in mainCRTStartup () at C:/M/mingw-w64-crt-git/src/mingw-w64/mingw-w64-crt/crt/crtexe.c:202
 * - Need to address all the stale TO-DOs below and clear them out :)
 *
 * To Do Before Next Release
 * -------------------------
 * - Thoroughly test config system (do overrides work as expected? XInput
 *   force settings?)
 * - Remove all occurrences of "using namespace std" from Nik's code.
 * - Standardize variable naming (recently introduced vars_like_this should be
 *   converted back to varsLikeThis).
 * - Update save state file revision (strings > 1024 chars are now supported).
 * - Fix BlockFile.cpp to use fstream!
 * - Check to make sure save states use explicitly-sized types for 32/64-bit
 *   compatibility (i.e., size_t, int, etc. not allowed).
 * - Make sure quitting while paused works.
 * - Add UI keys for balance setting?
 * - 5.1 audio support?
 *
 * Compile-Time Options
 * --------------------
 * - SUPERMODEL_WIN32: Define this if compiling on Windows.
 * - SUPERMODEL_OSX: Define this if compiling on Mac OS X.
 * - SUPERMODEL_DEBUGGER: Enable the debugger.
 * - DEBUG: Debug mode (use with caution, produces large logs of game behavior)
 */

#include <new>
#include <cmath>
#include <cstdio>
#ifdef SUPERMODEL_PS5
#include <xmmintrin.h>
#include "OSD/Thread.h"
#endif
#include <cstring>
#include <cstdarg>
#include <memory>
#include <vector>
#include <algorithm>
#include <atomic>
#include <thread>
#include <chrono>
#include <GL/glew.h>
#ifdef SUPERMODEL_PS5
#include <EGL/egl.h>
#endif
#ifdef SUPERMODEL_PS5
extern void PS5Crumb(const char *msg);
#define PS5_CRUMB(msg) PS5Crumb(msg)
#else
#define PS5_CRUMB(msg) do {} while (0)
#endif

#ifdef SUPERMODEL_WIN32
#include "DirectInputSystem.h"
#include "WinOutputs.h"
#endif
#include "NetOutputs.h"

#include "Supermodel.h"
#include "Util/Format.h"
#include "Util/NewConfig.h"
#include "Util/ConfigBuilders.h"
#include "OSD/FileSystemPath.h"
#include "GameLoader.h"
#ifdef SUPERMODEL_PS5_MENU
#include "OSD/PS5/PS5Menu.h"
#include "OSD/PS5/PS5IniEdit.h"
#include "OSD/PS5/GameButtons.h"
#include "OSD/PS5/GunTips.h"
#endif
#include "DATFile.h"
#include "SDLInputSystem.h"
#include "SDLIncludes.h"
#include "Debugger/SupermodelDebugger.h"
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
#include "Graphics/Legacy3D/Legacy3D.h"
#endif
#include "Graphics/New3D/New3D.h"
#include "Model3/IEmulator.h"
#include "Model3/Model3.h"
#include "Model3/NvramSettings.h"
#include "Pro1000/Pro1000.h"
#include "Network/NetServer.h"
#include "Graphics/Render2D.h"
#include "Graphics/Pro1000Render2D.h"
#include "Model1/Model1.h"
#include "Model2/Model2.h"
#include "Model1/LinkedModel1.h"
#include "Model2/LinkedModel2.h"
#include "System32/LinkedSystem32.h"
#include "Model3/LinkedModel3.h"
#include "System32/System32.h"
#include "Graphics/Model1Render.h"
#include "Graphics/SplitRender.h"
#include "Graphics/Model3Split.h"
#include "Graphics/System32Render.h"
#include "Graphics/IRender2D.h"
#include "OSD/Audio.h"
#include "OSD/ConsoleInput.h"
#include "Graphics/New3D/VBO.h"
#include "Graphics/SuperAA.h"
#include "Sound/MPEG/MpegAudio.h"

#include <iostream>
#include "Util/BMPFile.h"

#include "Crosshair.h"
#include "OSD/ConfigFile.h"
// PS5: the timing, present and button lines in the console, for testing (Supermodel.ini PerfLog; off for release)
extern "C" { bool g_ps5PerfLog = false; }

#ifdef SUPERMODEL_PS5_VULKAN
#include "OSD/PS5/Vulkan/VkVideo.h"
#include "OSD/PS5/Vulkan/VkModel3.h"
#include "OSD/PS5/Vulkan/VkPresenter.h"
#include "OSD/PS5/Station/StationHost.h"
#include "OSD/PS5/PS5Gyro.h"
#include "OSD/PS5/PS5Wheel.h"
#endif
#include "Gui.h"


/******************************************************************************
 Global Run-time Config
******************************************************************************/

static const std::string s_analysisPath = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Analysis);
static const std::string s_configFilePath = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Config) << "Supermodel.ini";
static const std::string s_gameXMLFilePath = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Config) << "Games.xml";
static const std::string s_musicXMLFilePath = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Config) << "Music.xml";
static const std::string s_logFilePath = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Log) << "Supermodel.log";

static Util::Config::Node s_runtime_config("Global");


/******************************************************************************
 Display Management
******************************************************************************/

SDL_Window *s_window = nullptr;

/*
 * Position and size of rectangular region within OpenGL display to render to.
 * Unlike the config tree, these end up containing the actual resolution (and
 * computed offsets within the viewport) that will be rendered based on what
 * was obtained from SDL.
 */
static unsigned  xOffset, yOffset;      // offset of renderer output within OpenGL viewport
static unsigned  xRes, yRes;            // renderer output resolution (can be smaller than GL viewport)
static unsigned  totalXRes, totalYRes;  // total resolution (the whole GL viewport)
static int aaValue = 1;                 // default is 1 which is no aa
static CRTcolor CRTcolors = CRTcolor::None; // default to no gamma/color adaption being done

/*
 * Crosshair stuff
 */
static CCrosshair* s_crosshair = nullptr;

static Result SetGLGeometry(unsigned *xOffsetPtr, unsigned *yOffsetPtr, unsigned *xResPtr, unsigned *yResPtr, unsigned *totalXResPtr, unsigned *totalYResPtr, bool keepAspectRatio)
{
  // What resolution did we actually get?
  int actualWidth;
  int actualHeight;
#ifdef SUPERMODEL_PS5_VULKAN
  // The Vulkan screen (VkVideo): its mode's size; the renderers draw at the
  // native size and the presenter fits the picture.
  actualWidth = PS5VkVideo::ScreenWidth();
  actualHeight = PS5VkVideo::ScreenHeight();
#else
  SDL_GetWindowSize(s_window, &actualWidth, &actualHeight);
#endif
  *totalXResPtr = actualWidth;
  *totalYResPtr = actualHeight;

  // If required, fix the aspect ratio of the resolution that the user passed to match Model 3 ratio
  float xResF = float(*xResPtr);
  float yResF = float(*yResPtr);
  if (keepAspectRatio)
  {
    float model3Ratio = float(496.0/384.0);
    if (yResF < (xResF/model3Ratio))
      xResF = yResF*model3Ratio;
    if (xResF < (yResF*model3Ratio))
      yResF = xResF/model3Ratio;
  }

  // Center the visible area
  *xOffsetPtr = (*xResPtr - (unsigned) xResF)/2;
  *yOffsetPtr = (*yResPtr - (unsigned) yResF)/2;

  // If the desired resolution is smaller than what we got, re-center again
  if (int(*xResPtr) < actualWidth)
    *xOffsetPtr += (actualWidth - *xResPtr)/2;
  if (int(*yResPtr) < actualHeight)
    *yOffsetPtr += (actualHeight - *yResPtr)/2;

#ifdef SUPERMODEL_PS5_VULKAN
  *xResPtr = (unsigned) xResF;
  *yResPtr = (unsigned) yResF;
  // (the setting itself: a split screen's viewport is the whole display, but its
  // picture keeps its shape)
  PS5VkVideo::SetStretch(s_runtime_config["Stretch"].ValueAs<bool>());
  return Result::OKAY;
#else
  // OpenGL initialization
  glViewport(0,0,*xResPtr,*yResPtr);
  glClearColor(0.0,0.0,0.0,0.0);
  glClearDepth(1.0);
  glDepthFunc(GL_LESS);
  glEnable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);

  // Clear both buffers to ensure a black border
  for (int i = 0; i < 3; i++)
  {
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    SDL_GL_SwapWindow(s_window);
  }

  // Write back resolution parameters
  *xResPtr = (unsigned) xResF;
  *yResPtr = (unsigned) yResF;

  UINT32 correction = (UINT32)(((*yResPtr / 384.) * 2.) + 0.5); // due to the 2D layer compensation (2 pixels off)

  glEnable(GL_SCISSOR_TEST);

  // Scissor box (to clip visible area)
  if (s_runtime_config["WideScreen"].ValueAsDefault<bool>(false))
  {
    glScissor(0* aaValue, correction* aaValue, *totalXResPtr * aaValue, (*totalYResPtr - (correction * 2)) * aaValue);
  }
  else
  {
    glScissor((*xOffsetPtr + correction) * aaValue, (*yOffsetPtr + correction) * aaValue, (*xResPtr - (correction * 2)) * aaValue, (*yResPtr - (correction * 2)) * aaValue);
  }
  return Result::OKAY;
#endif
}

// static void GLAPIENTRY DebugCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message, const void* userParam)
// {
//     printf("OGLDebug:: 0x%X: %s\n", id, message);
// }

// In windows with an nvidia card (sorry not tested anything else) you can customise the resolution.
// This also allows you to set a totally custom refresh rate. Apparently you can drive most monitors at
// 57.5fps with no issues. Anyway this code will automatically pick up your custom refresh rate, and set it if it exists.
// If it doesn't exist, then it'll probably just default to 60 or whatever your refresh rate is.
static void SetFullScreenRefreshRate()
{
    float refreshRateHz = std::abs(s_runtime_config["RefreshRate"].ValueAs<float>());

    if (refreshRateHz > 57.f && refreshRateHz < 58.f) {

        int display_in_use = 0; /* Only using first display */

        int display_mode_count = SDL_GetNumDisplayModes(display_in_use);
        if (display_mode_count < 1) {
            return;
        }

        for (int i = 0; i < display_mode_count; ++i) {

            SDL_DisplayMode mode;

            if (SDL_GetDisplayMode(display_in_use, i, &mode) != 0) {
                return;
            }

            if (SDL_BITSPERPIXEL(mode.format) >= 24 && (unsigned)mode.w == totalXRes && (unsigned)mode.h == totalYRes) {
                if (mode.refresh_rate == 57 || mode.refresh_rate == 58) {       // nvidia is fairly flexible in what refresh rate windows will show, so we can match either 57 or 58,
                    int result = SDL_SetWindowDisplayMode(s_window, &mode);     // both are totally non standard frequencies and shouldn't be set incorrectly
                    if (result == 0) {
                        printf("Custom fullscreen mode set: %ix%i@57.524 Hz\n", mode.w, mode.h);
                    }
                    break;
                }
            }
        }
    }
}

/*
 * CreateGLScreen():
 *
 * Creates an OpenGL display surface of the requested size. xOffset and yOffset
 * are used to return a display surface offset (for OpenGL viewport commands)
 * because the actual drawing area may need to be adjusted to preserve the
 * Model 3 aspect ratio. The new resolution will be passed back as well -- both
 * the adjusted viewable area resolution and the total resolution.
 *
 * NOTE: keepAspectRatio should always be true. It has not yet been tested with
 * the wide screen hack.
 */
static Result CreateGLScreen(bool coreContext, const std::string &caption, bool focusWindow, unsigned *xOffsetPtr, unsigned *yOffsetPtr, unsigned *xResPtr, unsigned *yResPtr, unsigned *totalXResPtr, unsigned *totalYResPtr, bool keepAspectRatio, bool fullScreen)
{
#ifdef SUPERMODEL_PS5_VULKAN
  // The Vulkan screen (RADV on VideoOut) instead of an OpenGL window: a
  // 120 Hz mode when the TV and the package offer one (Ps5Output120Hz), as
  // the OpenGL build's VRR output.
  (void)coreContext; (void)caption; (void)focusWindow; (void)fullScreen;
  PS5_CRUMB("CreateGLScreen: Vulkan screen");
  // VideoOutRate in Supermodel.ini (60 or 120, passed on by PS5Main as
  // SUPERMODEL_VK_HZ); without it, Ps5Output120Hz.
  const char *hzEnv = getenv("SUPERMODEL_VK_HZ");
  const bool want120 = hzEnv ? atoi(hzEnv) == 120 : s_runtime_config["Ps5Output120Hz"].ValueAsDefault<bool>(true);
  if (!PS5VkVideo::Open(want120))
    return ErrorLog("Unable to open the Vulkan screen (see console.txt).");
  printf("GPU info: Vulkan (RADV), %s\n\n", PS5VkVideo::Describe());
  PS5_CRUMB("CreateGLScreen: Vulkan screen open");
  *xResPtr = PS5VkVideo::ScreenWidth();
  *yResPtr = PS5VkVideo::ScreenHeight();
  return SetGLGeometry(xOffsetPtr, yOffsetPtr, xResPtr, yResPtr, totalXResPtr, totalYResPtr, keepAspectRatio);
#else
  GLenum err;

  // Call only once per program session (this is because of issues with
  // DirectInput when the window is destroyed and a new one created). Use
  // ResizeGLScreen() to change resolutions instead.
  if (s_window != nullptr)
  {
    return ErrorLog("Internal error: CreateGLScreen() called more than once");
  }

  // Initialize video subsystem
  PS5_CRUMB("CreateGLScreen: SDL_Init(VIDEO)");
  if (SDL_Init(SDL_INIT_VIDEO) != 0)
    return ErrorLog("Unable to initialize SDL video subsystem: %s\n", SDL_GetError());

  // Important GL attributes
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE,8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE,8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE,8);
  if(s_runtime_config["New3DEngine"].ValueAsDefault<bool>(true))
  {
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE,0);
  }
  else
  {
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE,8);
  }
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);

  if (coreContext) {
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  }

  // Set video mode
#ifdef SUPERMODEL_PS5
  {
    // The PS5 OpenGL driver's SDL backend takes exactly one 1920x1080 OpenGL
    // window that is not resizable; full screen is implicit.
    char msg[160];
    snprintf(msg, sizeof(msg), "CreateGLScreen: SDL_CreateWindow requested %ux%u fullscreen=%d core=%d",
             *xResPtr, *yResPtr, fullScreen ? 1 : 0, coreContext ? 1 : 0);
    PS5_CRUMB(msg);
    *xResPtr = 1920;
    *yResPtr = 1080;
    s_window = SDL_CreateWindow(caption.c_str(), SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
    if (s_window == nullptr)
      PS5_CRUMB((std::string("CreateGLScreen: SDL_CreateWindow failed: ") + SDL_GetError()).c_str());
  }
#else
  PS5_CRUMB("CreateGLScreen: SDL_CreateWindow");
  s_window = SDL_CreateWindow(caption.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, *xResPtr, *yResPtr, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | (fullScreen ? SDL_WINDOW_FULLSCREEN : 0));
#endif
  if (nullptr == s_window)
  {
    ErrorLog("Unable to create an OpenGL display: %s\n", SDL_GetError());
    return Result::FAIL;
  }

  if (focusWindow)
  {
    SDL_RaiseWindow(s_window);
  }

  // Create OpenGL context
  PS5_CRUMB("CreateGLScreen: SDL_GL_CreateContext");
  SDL_GLContext context = SDL_GL_CreateContext(s_window);
#ifdef SUPERMODEL_PS5
  if (nullptr == context)
    PS5_CRUMB((std::string("CreateGLScreen: SDL_GL_CreateContext failed: ") + SDL_GetError()).c_str());
#endif
  if (nullptr == context)
  {
    ErrorLog("Unable to create OpenGL context: %s\n", SDL_GetError());
    return Result::FAIL;
  }

  // Set vsync
  SDL_GL_SetSwapInterval(s_runtime_config["VSync"].ValueAsDefault<bool>(false) ? 1 : 0);

  // Set the context as the current window context
  SDL_GL_MakeCurrent(s_window, context);

  // Initialize GLEW, allowing us to use features beyond OpenGL 1.2
  err = glewInit();
#ifdef GLEW_ERROR_NO_GLX_DISPLAY
  // Wayland: SDL's context is EGL, so there's no GLX display. GLEW has loaded
  // the GL functions by then and fails only on its GLX extensions, unused here.
  if (GLEW_ERROR_NO_GLX_DISPLAY == err)
    err = GLEW_OK;
#endif
  if (GLEW_OK != err)
  {
    ErrorLog("OpenGL initialization failed: %s\n", glewGetErrorString(err));
    return Result::FAIL;
  }

  // print some basic GPU info
  PS5_CRUMB("CreateGLScreen: context current");
  GLint profile = 0;
  glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);

  printf("GPU info: %s ", glGetString(GL_VERSION));

  if (profile & GL_CONTEXT_CORE_PROFILE_BIT) {
      printf("(core profile)");
  }

  if (profile & GL_CONTEXT_COMPATIBILITY_PROFILE_BIT) {
      printf("(compatibility profile)");
  }

  printf("\n\n");

  //glDebugMessageCallback(DebugCallback, NULL);
  //glDebugMessageControl(GL_DONT_CARE,GL_DONT_CARE,GL_DONT_CARE, 0, 0, GL_TRUE);
  //glEnable(GL_DEBUG_OUTPUT);

  return SetGLGeometry(xOffsetPtr, yOffsetPtr, xResPtr, yResPtr, totalXResPtr, totalYResPtr, keepAspectRatio);
#endif
}

static void DestroyGLScreen()
{
#ifdef SUPERMODEL_PS5_VULKAN
  PS5VkVideo::Close();
#endif
  if (s_window != nullptr)
  {
    SDL_GL_DeleteContext(SDL_GL_GetCurrentContext());
    SDL_DestroyWindow(s_window);
  }
}

static Result ResizeGLScreen(unsigned *xOffsetPtr, unsigned *yOffsetPtr, unsigned *xResPtr, unsigned *yResPtr, unsigned *totalXResPtr, unsigned *totalYResPtr, bool keepAspectRatio, bool fullScreen)
{
#ifdef SUPERMODEL_PS5_VULKAN
  (void)fullScreen;
  return SetGLGeometry(xOffsetPtr, yOffsetPtr, xResPtr, yResPtr, totalXResPtr, totalYResPtr, keepAspectRatio);
#endif
  // Set full screen mode
  if (SDL_SetWindowFullscreen(s_window, fullScreen ? SDL_WINDOW_FULLSCREEN : 0) < 0)
  {
    ErrorLog("Unable to enter %s mode: %s\n", fullScreen ? "fullscreen" : "windowed", SDL_GetError());
    return Result::FAIL;
  }

  return SetGLGeometry(xOffsetPtr, yOffsetPtr, xResPtr, yResPtr, totalXResPtr, totalYResPtr, keepAspectRatio);
}

/*
 * PrintGLInfo():
 *
 * Queries and prints OpenGL information. A full list of extensions can
 * optionally be printed.
 */
static void PrintGLInfo(bool createScreen, bool infoLog, bool printExtensions)
{
#ifdef SUPERMODEL_PS5_VULKAN
  (void)createScreen; (void)printExtensions;
  if (infoLog) InfoLog("Vulkan (RADV): %s", PS5VkVideo::Describe());
  else         printf("Vulkan (RADV): %s\n", PS5VkVideo::Describe());
#else
  unsigned xOffset, yOffset, xRes=496, yRes=384, totalXRes, totalYRes;
  if (createScreen)
  {
    if (Result::OKAY != CreateGLScreen(s_runtime_config["New3DEngine"].ValueAs<bool>(), "Supermodel - Querying OpenGL Information...", false, &xOffset, &yOffset, &xRes, &yRes, &totalXRes, &totalYRes, false, false))
    {
      ErrorLog("Unable to query OpenGL.\n");
      return;
    }
  }

  GLint value;
  if (infoLog)  InfoLog("OpenGL information:");
  else             puts("OpenGL information:\n");
  const GLubyte *str = glGetString(GL_VENDOR);
  if (infoLog)  InfoLog("  Vendor                   : %s", str);
  else           printf("  Vendor                   : %s\n", str);
  str = glGetString(GL_RENDERER);
  if (infoLog)  InfoLog("  Renderer                 : %s", str);
  else           printf("  Renderer                 : %s\n", str);
  str = glGetString(GL_VERSION);
  if (infoLog)  InfoLog("  Version                  : %s", str);
  else           printf("  Version                  : %s\n", str);
  str = glGetString(GL_SHADING_LANGUAGE_VERSION);
  if (infoLog)  InfoLog("  Shading Language Version : %s", str);
  else           printf("  Shading Language Version : %s\n", str);
  glGetIntegerv(GL_MAX_ELEMENTS_VERTICES, &value);
  if (infoLog)  InfoLog("  Maximum Vertex Array Size: %d vertices", value);
  else           printf("  Maximum Vertex Array Size: %d vertices\n", value);
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &value);
  if (infoLog)  InfoLog("  Maximum Texture Size     : %d texels", value);
  else           printf("  Maximum Texture Size     : %d texels\n", value);
  glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &value);
  if (infoLog)  InfoLog("  Maximum Vertex Attributes: %d", value);
  else           printf("  Maximum Vertex Attributes: %d\n", value);
  glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &value);
  if (infoLog)  InfoLog("  Maximum Vertex Uniforms  : %d", value);
  else           printf("  Maximum Vertex Uniforms  : %d\n", value);
  glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &value);
  if (infoLog)  InfoLog("  Maximum Texture Img Units: %d", value);
  else           printf("  Maximum Texture Img Units: %d\n", value);
  if (printExtensions)
  {
    str = glGetString(GL_EXTENSIONS);
    char *strLocal = (char *) malloc((strlen((char *) str)+1)*sizeof(char));
    if (NULL == strLocal)
    {
      if (infoLog)  InfoLog("  Supported Extensions     : %s", str);
      else           printf("  Supported Extensions     : %s\n", str);
    }
    else
    {
      strcpy(strLocal, (char *) str);
      if (infoLog)  InfoLog("  Supported Extensions     : %s", (strLocal = strtok(strLocal, " \t\n")));
      else           printf("  Supported Extensions     : %s\n", (strLocal = strtok(strLocal, " \t\n")));
      char* strLocalTmp = strLocal;
      while ((strLocalTmp = strtok(NULL, " \t\n")) != NULL)
      {
        if (infoLog)  InfoLog("                             %s", strLocalTmp);
        else           printf("                             %s\n", strLocalTmp);
      }
    }
    free(strLocal);
  }
  if (infoLog)  InfoLog("");
  else      printf("\n");
#endif
}

#ifdef DEBUG
static void PrintBAT(unsigned regu, unsigned regl)
{
  uint32_t batu = ppc_read_spr(regu);
  uint32_t batl = ppc_read_spr(regl);
  uint32_t bepi = batu >> (31 - 14);
  uint32_t bl = (batu >> (31 - 29)) & 0x7ff;
  bool vs = batu & 2;
  bool vp = batu & 1;
  uint32_t brpn = batl >> (31 - 14);
  uint32_t wimg = (batl >> (31 - 28)) & 0xf;
  uint32_t pp = batl & 3;
  uint32_t size = (bl + 1) * 128 * 1024;
  uint32_t ea_base = bepi << (31 - 14);
  uint32_t ea_limit = ea_base + size - 1;
  uint32_t pa_base = brpn << (31 - 14);
  uint32_t pa_limit = pa_base + size - 1;
  printf("%08X-%08X -> %08X-%08X ", ea_base, ea_limit, pa_base, pa_limit);
  printf("%c%c%c%c ", (wimg&8)?'W':'-', (wimg&4)?'I':'-', (wimg&2)?'M':'-', (wimg&1)?'G':'-');
  printf("PP=");
  if (pp == 0)
    printf("NA");
  else if (pp == 2)
    printf("RW");
  else
    printf("RO");
  printf(" Vs=%d Vp=%d", vs, vp);
}
#endif

#ifdef DEBUG
static void DumpPPCRegisters(IBus *bus)
{
  for (int i = 0; i < 32; i += 4)
  {
    printf("R%d=%08X\tR%d=%08X\tR%d=%08X\tR%d=%08X\n",
           i + 0, ppc_get_gpr(i + 0),
           i + 1, ppc_get_gpr(i + 1),
           i + 2, ppc_get_gpr(i + 2),
           i + 3, ppc_get_gpr(i + 3));
  }
  printf("PC =%08X\n", ppc_get_pc());
  printf("LR =%08X\n", ppc_get_lr());
  printf("DBAT0U=%08X\tIBAT0U=%08X\n", ppc_read_spr(SPR603E_DBAT0U), ppc_read_spr(SPR603E_IBAT0U));
  printf("DBAT0L=%08X\tIBAT0L=%08X\n", ppc_read_spr(SPR603E_DBAT0L), ppc_read_spr(SPR603E_IBAT0L));
  printf("DBAT1U=%08X\tIBAT1U=%08X\n", ppc_read_spr(SPR603E_DBAT1U), ppc_read_spr(SPR603E_IBAT1U));
  printf("DBAT1L=%08X\tIBAT1L=%08X\n", ppc_read_spr(SPR603E_DBAT1L), ppc_read_spr(SPR603E_IBAT1L));
  printf("DBAT2U=%08X\tIBAT2U=%08X\n", ppc_read_spr(SPR603E_DBAT2U), ppc_read_spr(SPR603E_IBAT2U));
  printf("DBAT2L=%08X\tIBAT2L=%08X\n", ppc_read_spr(SPR603E_DBAT2L), ppc_read_spr(SPR603E_IBAT2L));
  printf("DBAT3U=%08X\tIBAT3U=%08X\n", ppc_read_spr(SPR603E_DBAT3U), ppc_read_spr(SPR603E_IBAT3U));
  printf("DBAT3L=%08X\tIBAT3L=%08X\n", ppc_read_spr(SPR603E_DBAT3L), ppc_read_spr(SPR603E_IBAT3L));
  for (int i = 0; i < 10; i++)
    printf("SR%d =%08X VSID=%06X\n", i, ppc_read_sr(i), ppc_read_sr(i) & 0x00ffffff);
  for (int i = 10; i < 16; i++)
    printf("SR%d=%08X VSID=%06X\n", i, ppc_read_sr(i), ppc_read_sr(i) & 0x00ffffff);
  printf("SDR1=%08X\n", ppc_read_spr(SPR603E_SDR1));
  printf("\n");
  printf("DBAT0: "); PrintBAT(SPR603E_DBAT0U, SPR603E_DBAT0L); printf("\n");
  printf("DBAT1: "); PrintBAT(SPR603E_DBAT1U, SPR603E_DBAT1L); printf("\n");
  printf("DBAT2: "); PrintBAT(SPR603E_DBAT2U, SPR603E_DBAT2L); printf("\n");
  printf("DBAT3: "); PrintBAT(SPR603E_DBAT3U, SPR603E_DBAT3L); printf("\n");
  printf("IBAT0: "); PrintBAT(SPR603E_IBAT0U, SPR603E_IBAT0L); printf("\n");
  printf("IBAT1: "); PrintBAT(SPR603E_IBAT1U, SPR603E_IBAT1L); printf("\n");
  printf("IBAT2: "); PrintBAT(SPR603E_IBAT2U, SPR603E_IBAT2L); printf("\n");
  printf("IBAT3: "); PrintBAT(SPR603E_IBAT3U, SPR603E_IBAT3L); printf("\n");
  printf("\n");
  /*
  printf("First PTEG:\n");
  uint32_t ptab = ppc_read_spr(SPR603E_SDR1) & 0xffff0000;
  for (int i = 0; i < 65536/8; i++)
  {
    uint64_t pte = bus->Read64(ptab + i*8);
    uint32_t vsid = (pte >> (32 + (31 - 24))) & 0x00ffffff;
    uint32_t rpn = pte & 0xfffff000;
    int wimg = (pte >> 3) & 0xf;
    bool v = pte & 0x8000000000000000ULL;
    printf("  %d: %016llX V=%d VSID=%06X RPN=%08X WIMG=%c%c%c%c\n", i, pte, v, vsid, rpn, (wimg&8)?'W':'-', (wimg&4)?'I':'-', (wimg&2)?'M':'-', (wimg&1)?'G':'-');
  }
  */
}
#endif

static void SaveFrameBuffer(const std::string& file)
{
#ifdef SUPERMODEL_PS5_VULKAN
  // Copied from the screen's image when a later frame is drawn, and written
  // as a PNG on a worker thread (CVulkanContext::RequestScreenshot)
  if (!PS5Vk::RequestScreenshot(file))
    ErrorLog("Screenshots can't be taken on this screen (%s)", file.c_str());
#else
    std::shared_ptr<uint8_t> pixels(new uint8_t[totalXRes * totalYRes * 4], std::default_delete<uint8_t[]>());
    glReadPixels(0, 0, totalXRes, totalYRes, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
    Util::WriteSurfaceToBMP<Util::RGBA8>(file, pixels.get(), totalXRes, totalYRes, true);
#endif
}

void Screenshot()
{
    // Make a screenshot
    time_t now = std::time(nullptr);
    tm* ltm = std::localtime(&now);
    std::string file = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Screenshots)
        << "Screenshot_"
        << std::setfill('0') << std::setw(4) << (1900 + ltm->tm_year)
        << '-'
        << std::setw(2) << (1 + ltm->tm_mon)
        << '-'
        << std::setw(2) << ltm->tm_mday
        << "_("
        << std::setw(2) << ltm->tm_hour
        << '-'
        << std::setw(2) << ltm->tm_min
        << '-'
        << std::setw(2) << ltm->tm_sec
#ifdef SUPERMODEL_PS5_VULKAN
        << ").png";
#else
        << ").bmp";
#endif

    std::cout << "Screenshot created: " << file << std::endl;
    SaveFrameBuffer(file);
}

/******************************************************************************
 Render State Analysis
******************************************************************************/

#ifdef DEBUG

#include "Model3/Model3GraphicsState.h"
#include "OSD/SDL/PolyAnalysis.h"
#include <fstream>

static std::string s_gfxStatePath;
static const std::string k_gfxAnalysisPath = "GraphicsAnalysis/";

static std::string GetFileBaseName(const std::string &file)
{
  std::string base = file;
  size_t pos = file.find_last_of('/');
  if (pos != std::string::npos)
    base = file.substr(pos + 1);
  pos = file.find_last_of('\\');
  if (pos != std::string::npos)
    base = file.substr(pos + 1);
  return base;
}

static void TestPolygonHeaderBits(IEmulator *Emu)
{
  const static std::vector<uint32_t> unknownPolyBits
  {
    0xffffffff,
    0x000000ab, // actual color
    0x000000fc,
    0x000000c0,
    0x000000a0,
    0xffffff60,
    0xff0300ff  // contour, luminous, etc.
  };

  const std::vector<uint32_t> unknownCullingNodeBits
  {
    0xffffffff,
    0x00000000,
    0x00000000,
    0x00000000,
    0x00000000,
    0x00000000,
    0x00000000,
    0x00000000,
    0x00000000,
    0x00000000
  };

  GLint readBuffer;
  glGetIntegerv(GL_READ_BUFFER, &readBuffer);
  glReadBuffer(GL_FRONT);

  // Render separate image for each unknown bit
  s_runtime_config.Set("Debug/ForceFlushModels", true);
  for (int idx = 0; idx < 7; idx++)
  {
    for (int bit = 0; bit < 32; bit++)
    {
      uint32_t mask = 1 << bit;
      s_runtime_config.Set("Debug/HighlightPolyHeaderIdx", idx);
      s_runtime_config.Set("Debug/HighlightPolyHeaderMask", mask);
      if ((unknownPolyBits[idx] & mask))
      {
        Emu->RenderFrame();
        std::string file = Util::Format() << k_gfxAnalysisPath << GetFileBaseName(s_gfxStatePath) << "." << "poly" << "." << idx << "_" << Util::Hex(mask) << ".bmp";
        SaveFrameBuffer(file);
      }
    }
  }

  for (int idx = 0; idx < 10; idx++)
  {
    for (int bit = 0; bit < 32; bit++)
    {
      uint32_t mask = 1 << bit;
      s_runtime_config.Set("Debug/HighlightCullingNodeIdx", idx);
      s_runtime_config.Set("Debug/HighlightCullingNodeMask", mask);
      if ((unknownCullingNodeBits[idx] & mask))
      {
        Emu->RenderFrame();
        std::string file = Util::Format() << k_gfxAnalysisPath << GetFileBaseName(s_gfxStatePath) << "." << "culling" << "." << idx << "_" << Util::Hex(mask) << ".bmp";
        SaveFrameBuffer(file);
      }
    }
  }

  glReadBuffer(readBuffer);

  // Generate the HTML GUI
  std::string file = Util::Format() << k_gfxAnalysisPath << "_" << GetFileBaseName(s_gfxStatePath) << ".html";
  std::ofstream fs(file);
  if (!fs.good())
    ErrorLog("Unable to open '%s' for writing.", file.c_str());
  else
  {
    std::string contents = s_polyAnalysisHTMLPrologue;
    contents += "    var g_file_base_name = '" + GetFileBaseName(s_gfxStatePath) + "';\n";
    contents += "    var g_unknown_poly_bits = [" + std::string(Util::Format(",").Join(unknownPolyBits)) + "];\n";
    contents += "    var g_unknown_culling_bits = [" + std::string(Util::Format(",").Join(unknownCullingNodeBits)) + "];\n";
    contents += s_polyAnalysisHTMLEpilogue;
    fs << contents;
    printf("Produced: %s\n", file.c_str());
  }
}

#endif


/******************************************************************************
 Save States and NVRAM

 Save states and NVRAM use the same basic format. When anything changes that
 breaks compatibility with previous versions of Supermodel, the save state
 and NVRAM version numbers must be incremented as needed.

 Header block name: "Supermodel Save State" or "Supermodel NVRAM State"
 Data: Save state file version (4-byte integer), ROM set ID (up to 9 bytes,
 including terminating \0).

 Different subsystems output their own blocks.
******************************************************************************/

static const int STATE_FILE_VERSION = 6;  // save state file version
static const int NVRAM_FILE_VERSION = 0;  // NVRAM file version
static unsigned s_saveSlot = 0;           // save state slot #

static bool CheckSaveStatesSupported(IEmulator *Emu)
{
  if (Emu->SupportsSaveStates())
    return true;
  puts("Save states are not supported for this system.");
  InfoLog("Save states are not supported for this system.");
  return false;
}

static bool SaveState(IEmulator *Emu, std::string file_path = std::string())
{
  if (!CheckSaveStatesSupported(Emu))
    return false;

  CBlockFile  SaveState;

  if (file_path.empty())
    file_path = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Saves) << Emu->GetGame().name << ".st" << s_saveSlot;
  if (Result::OKAY != SaveState.Create(file_path, "Supermodel Save State", "Supermodel Version " + SupermodelVersion()))
  {
    ErrorLog("Unable to save state to '%s'.", file_path.c_str());
    return false;
  }

  // Write file format version and ROM set ID to header block
  int32_t fileVersion = STATE_FILE_VERSION;
  SaveState.Write(&fileVersion, sizeof(fileVersion));
  SaveState.Write(Emu->GetGame().name);

  // Save state
  Emu->SaveState(&SaveState);
  SaveState.Close();
  printf("Saved state to '%s'.\n", file_path.c_str());
  InfoLog("Saved state to '%s'.", file_path.c_str());
  return true;
}

static bool LoadState(IEmulator *Emu, std::string file_path = std::string())
{
  if (!CheckSaveStatesSupported(Emu))
    return false;

  CBlockFile  SaveState;

  // Generate file path
  if (file_path.empty())
    file_path = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Saves) << Emu->GetGame().name << ".st" << s_saveSlot;

  // Open and check to make sure format is correct
  if (Result::OKAY != SaveState.Load(file_path))
  {
    ErrorLog("Unable to load state from '%s'.", file_path.c_str());
    return false;
  }

  if (Result::OKAY != SaveState.FindBlock("Supermodel Save State"))
  {
    ErrorLog("'%s' does not appear to be a valid save state file.", file_path.c_str());
    return false;
  }

  int32_t fileVersion;
  SaveState.Read(&fileVersion, sizeof(fileVersion));
  if (fileVersion != STATE_FILE_VERSION)
  {
    ErrorLog("'%s' is incompatible with this version of Supermodel.", file_path.c_str());
    return false;
  }

  // Load
  Emu->LoadState(&SaveState);
  SaveState.Close();
  printf("Loaded state from '%s'.\n", file_path.c_str());
  InfoLog("Loaded state from '%s'.", file_path.c_str());
  return true;
}

static void SaveNVRAM(IEmulator *Emu, bool quiet = false)
{
  CBlockFile  NVRAM;

  std::string file_path = Util::Format() << FileSystemPath::GetPath(FileSystemPath::NVRAM) << Emu->NVRAMName() << ".nv";
  if (Result::OKAY != NVRAM.Create(file_path, "Supermodel NVRAM State", "Supermodel Version " + SupermodelVersion()))
  {
    ErrorLog("Unable to save NVRAM to '%s'. Make sure directory exists!", file_path.c_str());
    return;
  }

  // Write file format version and ROM set ID to header block
  int32_t fileVersion = NVRAM_FILE_VERSION;
  NVRAM.Write(&fileVersion, sizeof(fileVersion));
  NVRAM.Write(Emu->GetGame().name);

  // Save NVRAM
  Emu->SaveNVRAM(&NVRAM);
  NVRAM.Close();
  if (!quiet)
    InfoLog("Saved NVRAM to '%s'.", file_path.c_str());
}

#ifdef SUPERMODEL_PS5
// The PS5's every-10-seconds NVRAM save: written to memory first (fast), and
// to the file on a worker thread only when it changed. Writing the file on the
// emulation thread held a frame for about 70 ms.
static std::vector<uint8_t> s_nvramImage;		// what the file holds
static std::atomic<bool> s_nvramWriting(false);

static void WaitNVRAMWriter()
{
  while (s_nvramWriting)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

static void AutosaveNVRAM(IEmulator *Emu)
{
  if (s_nvramWriting)
    return;                     // the last one is still being written

  CBlockFile NVRAM;
  NVRAM.CreateInMemory("Supermodel NVRAM State", "Supermodel Version " + SupermodelVersion());
  int32_t fileVersion = NVRAM_FILE_VERSION;
  NVRAM.Write(&fileVersion, sizeof(fileVersion));
  NVRAM.Write(Emu->GetGame().name);
  Emu->SaveNVRAM(&NVRAM);
  NVRAM.Close();
  const std::vector<uint8_t> &image = NVRAM.Memory();
  if (image.size() == s_nvramImage.size() && std::equal(image.begin(), image.end(), s_nvramImage.begin()))
    return;                     // unchanged
  s_nvramImage = image;

  std::string file_path = Util::Format() << FileSystemPath::GetPath(FileSystemPath::NVRAM) << Emu->NVRAMName() << ".nv";
  s_nvramWriting = true;
  std::thread([file_path, image = s_nvramImage]()
  {
    FILE *fp = fopen(file_path.c_str(), "wb");
    if (fp)
    {
      fwrite(image.data(), 1, image.size(), fp);
      fclose(fp);
    }
    s_nvramWriting = false;
  }).detach();
}
#endif

static void LoadNVRAM(IEmulator *Emu)
{
  CBlockFile  NVRAM;

  // Generate file path
  std::string file_path = Util::Format() << FileSystemPath::GetPath(FileSystemPath::NVRAM) << Emu->NVRAMName() << ".nv";

  // Open and check to make sure format is correct
  bool loaded = Result::OKAY == NVRAM.Load(file_path);
  if (!loaded && Emu->NVRAMName() != Emu->GetGame().name)
  {
    // Linked cabinets with no file of their own yet start from the single machine's
    file_path = Util::Format() << FileSystemPath::GetPath(FileSystemPath::NVRAM) << Emu->GetGame().name << ".nv";
    loaded = Result::OKAY == NVRAM.Load(file_path);
  }
  if (!loaded)
  {
    //ErrorLog("Unable to restore NVRAM from '%s'.", filePath);
    return;
  }

  if (Result::OKAY != NVRAM.FindBlock("Supermodel NVRAM State"))
  {
    ErrorLog("'%s' does not appear to be a valid NVRAM file.", file_path.c_str());
    return;
  }

  int32_t fileVersion;
  NVRAM.Read(&fileVersion, sizeof(fileVersion));
  if (fileVersion != NVRAM_FILE_VERSION)
  {
    ErrorLog("'%s' is incompatible with this version of Supermodel.", file_path.c_str());
    return;
  }

  // Load
  Emu->LoadNVRAM(&NVRAM);
  NVRAM.Close();
  InfoLog("Loaded NVRAM from '%s'.", file_path.c_str());
}


/*
static void PrintGLError(GLenum error)
{
  switch (error)
  {
  case GL_INVALID_ENUM:       printf("invalid enum\n"); break;
  case GL_INVALID_VALUE:      printf("invalid value\n"); break;
  case GL_INVALID_OPERATION:  printf("invalid operation\n"); break;
  case GL_STACK_OVERFLOW:     printf("stack overflow\n"); break;
  case GL_STACK_UNDERFLOW:    printf("stack underflow\n"); break;
  case GL_OUT_OF_MEMORY:      printf("out of memory\n"); break;
  case GL_TABLE_TOO_LARGE:    printf("table too large\n"); break;
  case GL_NO_ERROR:           break;
  default:                    printf("unknown error\n"); break;
  }
}
*/

/******************************************************************************
 Video Callbacks
******************************************************************************/

static CInputs *videoInputs = NULL;
#ifdef SUPERMODEL_PS5_MENU
static const Game *s_menuGame = nullptr;   // the running game, for the menu's title
static bool s_ps5ChangeGame = false;       // Supermodel() returned for "Change game"
// Enable Test Menu (the in-game menu), off at first and kept for each game in
// Config/TestMenu.ini ("Enabled = 1" in the game's section): on, a press of
// D-pad up presses the board's Test button and a press of D-pad down its
// Service button; off, the D-pad presses neither
static bool s_ps5TestMenu = false;
static uint32_t s_ps5TestMenuShown = 0;    // when it came on: its hint shows for 5 s
static std::string TestMenuPath()
{
  return Util::Format() << FileSystemPath::GetPath(FileSystemPath::Config) << "TestMenu.ini";
}
static bool TestMenuOn(const Game &game)
{
  for (auto &kv : PS5Ini::GetSection(TestMenuPath(), game.name))
    if (kv.first == "Enabled")
      return kv.second.find('1') != std::string::npos;
  return false;
}
static void TestMenuSet(const Game &game, bool on)
{
  s_ps5TestMenu = on;
  s_ps5TestMenuShown = on ? (SDL_GetTicks() ? SDL_GetTicks() : 1) : 0;
  PS5Ini::SetSection(TestMenuPath(), game.name, { { "Enabled", on ? "1" : "0" } });
  printf("[ps5-pad] %s: Enable Test Menu %s\n", game.name.c_str(), on ? "on (D-pad up: Test, D-pad down: Service)" : "off");
}
#ifdef SUPERMODEL_PS5_VULKAN
static bool s_ps5FromShelf = false;        // games are picked on StubStation's shelf ("Launch SS")

// The running game, for starting it again with another number of players
static std::string s_ps5ROM, s_ps5Want;    // its zip, and which game of a merged set
static bool s_ps5Restart = false;          // Supermodel() returned for that (with s_ps5ChangeGame)
static int s_ps5Players = 1;               // the players it runs with
static int s_ps5PlayersSetting = 0;        // LinkedPlayers as it started

// The most linked cabinets the game can have, 0 for none
static unsigned MaxLinkedPlayers(const Game &game)
{
  return game.platform == Game::PLATFORM_MODEL1 ? CLinkedModel1::MaxPlayers(game)
       : game.platform == Game::PLATFORM_MODEL2 ? CLinkedModel2::MaxPlayers(game)
       : game.platform == Game::PLATFORM_MODEL3 ? CLinkedModel3::MaxPlayers(game)
       : game.platform == Game::PLATFORM_SYSTEM32 ? CLinkedSystem32::MaxPlayers(game) : 0;
}

// Reset in a game menu. The number of linked cabinets is set as a game starts,
// so if the setting was changed since, the game starts again as it does from
// the shelf. True if it does. On Auto it also does when controllers were added
// (not when some are off: one may only have gone to sleep).
static bool ResetOrRestart(IEmulator *emu, const Game &game)
{
#ifdef SUPERMODEL_PS5_VULKAN
  const int most = int(MaxLinkedPlayers(game));
  if (most > 1 && !s_ps5ROM.empty())
  {
    const int setting = s_runtime_config["LinkedPlayers"].ValueAs<int>();
    const int wanted = setting ? setting : s_runtime_config["Network"].ValueAs<bool>() ? 1 : PS5Gyro::ConnectedPads();
    const int players = std::clamp(wanted, 1, most), running = std::min(s_ps5Players, most);
    if (players > running || (players < running && setting != s_ps5PlayersSetting))
    {
      printf("Reset: %d player(s) now, %d before: the game starts again.\n", players, running);
      s_ps5Restart = true;
      s_ps5ChangeGame = true;
      return true;
    }
  }
#endif
  emu->Reset();
  puts("Emulator reset.");
  return false;
}

// Each game's buttons as the player changed them in the in-game menu
// (Buttons): Config/Buttons.ini, a section a game, "Input<id> = mapping"
static const std::string s_buttonsPath = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Config) << "Buttons.ini";
// What a button can be: the station's labels in the same order (Cross, Circle,
// Square, Triangle, L1, R1, L2, R2, None)
static const char *const kPadMappings[] = { "JOY1_BUTTON1", "JOY1_BUTTON2", "JOY1_BUTTON3", "JOY1_BUTTON4", "JOY1_BUTTON5",
                                            "JOY1_BUTTON6", "JOY1_ZAXIS_POS", "JOY1_RZAXIS_POS", "NONE" };

static std::vector<std::shared_ptr<CInput>> InvertibleInputs(CInputs *inputs, const Game &game, int axis);

struct ButtonsHost
{
  IEmulator *emu = nullptr;
  CInputs *inputs = nullptr;
  const Game *game = nullptr;
  std::vector<std::shared_ptr<CInput>> list;   // the game's player 1 buttons
  std::vector<std::string> names;              // their names on the cabinet (GameButtons.h)
  std::vector<int> invert;                     // then Invert left/right (0) and up/down (1), Off or On
};

// The buttons of a game the player can change: player 1's switches of the
// game's controls, but the start, coin, service and test buttons, the
// joystick's directions and the guns' (which keep their triggers)
static void ListButtons(ButtonsHost *h)
{
  h->list.clear();
  h->names.clear();
  for (unsigned i = 0; i < h->inputs->Count(); i++)
  {
    std::shared_ptr<CInput> in = (*h->inputs)[i];
    if (!in || in->IsUIInput() || !in->IsConfigurable() || !(in->gameFlags & h->game->inputs))
      continue;
    if (!std::dynamic_pointer_cast<CSwitchInput>(in))
      continue;
    const std::string id = in->id, label = in->label ? in->label : "";
    if (label.rfind("P2 ", 0) == 0 || label.rfind("P3 ", 0) == 0 || label.rfind("P4 ", 0) == 0)
      continue;
    static const char *const skip[] = { "Start", "Coin", "Service", "Test", "Joy", "Trigger", "Offscreen", "Gun",
                                        "AnalogGun", "AnalogTrigger", "TwinJoy", "MagicalLever", "Fishing",
                                        "AnalogJoy2" };   // (player 2's: they follow player 1's)
    bool skipped = false;
    for (const char *p : skip)
      skipped = skipped || id.rfind(p, 0) == 0;
    // the fishing games' Cast and Select are buttons; their rod, stick and reel aren't
    if (id == "FishingCast" || id == "FishingSelect")
      skipped = false;
    // the gear lever's positions are directions, as is anything on a stick or
    // the D-pad: buttons only (L2 and R2 are buttons here)
    if (id.rfind("GearShift", 0) == 0 && id != "GearShiftUp" && id != "GearShiftDown")
      skipped = true;
    {
      const std::string m = in->GetMapping() ? in->GetMapping() : "";
      if (m.find("POV") != std::string::npos || m.find("XAXIS") != std::string::npos || m.find("YAXIS") != std::string::npos)
        skipped = true;
    }
    if (skipped)
      continue;
    // the cabinet's name for it, or none: a button the game doesn't read
    std::string name;
    const char *cabinet = PS5GameButtons::Name(h->game->name, h->game->parent, in->id, name);
    if (cabinet && !*cabinet)
      continue;
    if (!cabinet && (id == "Button5" || id == "Button6"))
      continue;   // only the cabinets with a 5th or 6th button name them
    if (!cabinet)
      name = label.rfind("P1 ", 0) == 0 ? label.substr(3) : label;
    h->list.push_back(in);
    h->names.push_back(name);
  }
  // the stick's directions turned over, for a game with a stick axis
  h->invert.clear();
  for (int axis = 0; axis < 2; axis++)
    if (!InvertibleInputs(h->inputs, *h->game, axis).empty())
      h->invert.push_back(axis);
}

static int ButtonChoice(const std::shared_ptr<CInput> &in)
{
  std::string m = in->GetMapping() ? in->GetMapping() : "";
  const size_t comma = m.find(',');
  if (comma != std::string::npos)
    m.resize(comma);
  for (int c = 0; c < int(sizeof(kPadMappings) / sizeof(kPadMappings[0])); c++)
    if (m == kPadMappings[c])
      return c;
  return -1;
}

// the player's changes of this game's buttons, over the defaults
// The games whose stick is the other way round on a pad (left/right, up/down)
static bool InvertPreset(const Game &game, int axis)
{
  static const char *const invertX[] = { "segawski", "topskatr" };   // Sega Water Ski's slide, Top Skater's curving
  if (axis == 0)
    for (const char *g : invertX)
      if (game.name == g || game.parent == g)
        return true;
  return false;
}

// A pad's whole stick axis in a mapping (JOY1_XAXIS, JOY2_RYAXIS, ..._INV),
// left/right (axis 0) or up/down (1)
static bool StickAxisPart(const std::string &part, int axis)
{
  if (part.rfind("JOY", 0) != 0)
    return false;
  std::string p = part;
  if (p.size() > 4 && p.compare(p.size() - 4, 4, "_INV") == 0)
    p.resize(p.size() - 4);
  const char *end = axis == 0 ? "XAXIS" : "YAXIS";
  return p.size() > 5 && p.compare(p.size() - 5, 5, end) == 0;
}

static std::string InvertedMapping(const char *mapping, int axis)
{
  std::string m = mapping ? mapping : "", out;
  size_t from = 0;
  while (from <= m.size())
  {
    size_t comma = m.find(',', from);
    if (comma == std::string::npos)
      comma = m.size();
    std::string part = m.substr(from, comma - from);
    if (StickAxisPart(part, axis))
    {
      if (part.compare(part.size() - 4, 4, "_INV") == 0)
        part.resize(part.size() - 4);
      else
        part += "_INV";
    }
    out += (out.empty() ? "" : ",") + part;
    from = comma + 1;
  }
  return out;
}

// The game's inputs on a stick axis (the guns' aim left out)
static std::vector<std::shared_ptr<CInput>> InvertibleInputs(CInputs *inputs, const Game &game, int axis)
{
  std::vector<std::shared_ptr<CInput>> list;
  for (unsigned i = 0; i < inputs->Count(); i++)
  {
    std::shared_ptr<CInput> in = (*inputs)[i];
    if (!in || in->IsUIInput() || !(in->gameFlags & game.inputs) || !in->GetMapping())
      continue;
    const std::string id = in->id;
    if (id.rfind("AnalogGun", 0) == 0 || id.rfind("Gun", 0) == 0)
      continue;
    const std::string m = in->GetMapping();
    size_t from = 0;
    bool has = false;
    while (from <= m.size() && !has)
    {
      size_t comma = m.find(',', from);
      if (comma == std::string::npos)
        comma = m.size();
      has = StickAxisPart(m.substr(from, comma - from), axis);
      from = comma + 1;
    }
    if (has)
      list.push_back(in);
  }
  return list;
}

// Whether a game's stick is inverted unless the player chose: its preset, or
// for up/down the shelf's "Invert stick up and down" in the games with an
// analog stick (the flight games)
static bool InvertDefault(const Game &game, int axis, CInputs *inputs)
{
  if (InvertPreset(game, axis))
    return true;
  if (axis == 1 && s_runtime_config["InvertStickY"].ValueAsDefault<bool>(false))
    for (const char *id : { "AnalogJoyY", "AnalogJoy2Y" })
      if (std::shared_ptr<CInput> in = (*inputs)[id])
        if (in->gameFlags & game.inputs)
          return true;
  return false;
}

static bool InvertOn(const Game &game, int axis, CInputs *inputs)
{
  for (auto &kv : PS5Ini::GetSection(s_buttonsPath, game.name))
    if (kv.first == (axis == 0 ? "InvertX" : "InvertY"))
      return kv.second.find('1') != std::string::npos;
  return InvertDefault(game, axis, inputs);
}

static void ApplyButtons(CInputs *inputs, const Game &game)
{
  for (auto &kv : PS5Ini::GetSection(s_buttonsPath, game.name))
  {
    if (kv.first.rfind("Input", 0) != 0)
      continue;
    std::shared_ptr<CInput> in = (*inputs)[kv.first.substr(5).c_str()];
    if (in)
    {
      in->SetMapping(kv.second.c_str());
      printf("[ps5-pad] %s: %s = %s\n", game.name.c_str(), in->id, kv.second.c_str());
    }
  }
  // Invert left/right and up/down (the in-game menu's Buttons, kept for the
  // game in Buttons.ini as InvertX and InvertY): the pad's stick axes in the
  // game's mappings turned over with _INV
  for (int axis = 0; axis < 2; axis++)
  {
    if (!InvertOn(game, axis, inputs))
      continue;
    for (const std::shared_ptr<CInput> &in : InvertibleInputs(inputs, game, axis))
    {
      std::string out = InvertedMapping(in->GetMapping(), axis);
      in->SetMapping(out.c_str());
      printf("[ps5-pad] %s: %s = %s (inverted)\n", game.name.c_str(), in->id, out.c_str());
    }
  }
}
#endif
#endif
static uint32_t currentInputs = 0;
#ifdef SUPERMODEL_PS5
static uint64_t s_ps5SwapTicks = 0;   // time spent in SDL_GL_SwapWindow
#endif
#ifdef SUPERMODEL_PS5
extern uint64_t g_ps5RenderSectionUs[10];  // Model3.cpp
// Async driver build only (ps5/patches/ps5-opengl-async.patch): total wait
// time and count per site (0 batch retire, 1 frame complete, 2 flip, 3 async collect)
extern "C" void ps5_driver_wait_sites(unsigned long long *ns, unsigned long long *n) __attribute__((weak));

// Controller diagnostics: every button press is logged to console.txt (first
// 300)
static int SDLCALL PS5EventWatch(void *, SDL_Event *e)
{
  static int logged = 0;
  switch (e->type)
  {
  case SDL_CONTROLLERBUTTONDOWN:
    if (g_ps5PerfLog && logged < 300)
    {
      logged++;
      printf("[ps5-pad] controller button %d (%s) down\n", e->cbutton.button,
             SDL_GameControllerGetStringForButton((SDL_GameControllerButton)e->cbutton.button));
    }
    break;
  case SDL_JOYBUTTONDOWN:
    if (g_ps5PerfLog && logged < 300)
    {
      logged++;
      printf("[ps5-pad] raw joystick button %d down\n", e->jbutton.button);
    }
    break;
  default:
    break;
  }
  return 1;
}
#endif

#ifdef SUPERMODEL_PS5
// The country written to the Model 3 games' NVRAM that keep one there
// (Model3/NvramSettings.h): the NvramCountry setting's choices, 0 leaves it
static const char *const s_nvramCountries[] = { nullptr, "usa", "export", "japan", "australia", "korea" };

// The NVRAM settings chosen in the shelf (NvramCountry, NvramStandalone,
// NvramDrink, NvramNude) written to the game's NVRAM, Model 3 or Model 2:
// 1 done (or nothing to do), 0 not yet (the game hasn't set up its NVRAM), 2
// changed now: the game is reset so it starts with them
static int PS5ApplyCountry(IEmulator *Emu, bool log)
{
  CModel3 *m3 = dynamic_cast<CModel3 *>(Emu);
  CModel2 *m2 = dynamic_cast<CModel2 *>(Emu);
  CLinkedModel3 *linked = dynamic_cast<CLinkedModel3 *>(Emu);
  if (linked)
    m3 = &linked->First();   // (the reset gives the others its settings)
  if (!m3 && !m2)
    return 1;
  NvramSettings::Choices choices;
  const int pick = s_runtime_config["NvramCountry"].ValueAs<int>();
  choices.country = pick > 0 && pick < int(sizeof(s_nvramCountries) / sizeof(s_nvramCountries[0])) ? s_nvramCountries[pick] : nullptr;
  choices.standalone = !linked && s_runtime_config["NvramStandalone"].ValueAs<bool>();
  choices.drink = s_runtime_config["NvramDrink"].ValueAs<bool>();
  choices.nude = s_runtime_config["NvramNude"].ValueAs<bool>();
  NvramSettings::Selection selection;
  if (!NvramSettings::SelectionFor(Emu->GetGame(), choices, selection))
  {
    if (log && choices.country && m3)
      printf("[ps5] %s: none of the NVRAM settings chosen in its NVRAM (left as it is)\n", Emu->GetGame().name.c_str());
    return 1;
  }
  const int r = m3 ? m3->ApplyNvramSettings(selection) : m2->ApplyNvramSettings(selection);
  if (r == 2)
  {
    std::string set;
    for (unsigned i = 0; i < unsigned(NvramSettings::Setting::Count); i++)
      if (selection.values[i])
        set += std::string(set.empty() ? "" : ", ") + selection.values[i];
    printf("[ps5] %s: NVRAM set to %s\n", Emu->GetGame().name.c_str(), set.c_str());
  }
  return r < 0 ? 0 : r == 2 ? 2 : 1;
}
#endif

#ifdef SUPERMODEL_PS5_VULKAN
// Light gun crosshairs, drawn by the menu's ImGui over the frame (the OpenGL
// build's CCrosshair::Update, without OpenGL). Done before the frame is drawn,
// because the Model 3 renderer draws the overlay inside the frame.
static void PS5VkGameOverlay()
{
  if (PS5Menu::IsOpen() || !totalXRes || !totalYRes)
    return;
  // the frame rate (Show frame rate). Not the dropped frames: they come as a game starts and loads, not as it plays
  // (the log still counts them)
  char corner[96] = "";
  if (s_runtime_config["ShowFrameRate"].ValueAs<bool>())
  {
    PS5VkVideo::GameFrames f = PS5VkVideo::TakeGameFrames();
    snprintf(corner, sizeof(corner), "%.1f fps", f.fps);
  }
  // Enable Test Menu's buttons, for 5 s after it comes on (or the game starts with it)
  if (s_ps5TestMenu && s_ps5TestMenuShown && SDL_GetTicks() - s_ps5TestMenuShown < 5000)
    snprintf(corner, sizeof(corner), "Test menu on: D-pad up is Test, D-pad down is Service.");
  unsigned crosshairs = videoInputs ? (s_runtime_config["Crosshairs"].ValueAs<unsigned>() & 3) : 0;
  CInputs *in = videoInputs;
  PS5Menu::Crosshair c[2];
  for (int i = 0; i < 2 && crosshairs; i++)
  {
    bool offscreen = false;
    const uint32_t analog = i ? Game::INPUT_ANALOG_GUN2 : Game::INPUT_ANALOG_GUN1;
    const uint32_t gun = i ? Game::INPUT_GUN2 : Game::INPUT_GUN1;
    if (currentInputs & analog)
    {
      c[i].x = (float)in->analogGunX[i]->value / 255.0f;
      c[i].y = (255.0f - (float)in->analogGunY[i]->value) / 255.0f;
      offscreen = in->analogTriggerLeft[i]->value || in->analogTriggerRight[i]->value;
    }
    else if (currentInputs & gun)
    {
      c[i].x = ((float)in->gunX[i]->value - 150.0f) / (651.0f - 150.0f);
      c[i].y = ((float)in->gunY[i]->value - 80.0f) / (465.0f - 80.0f);
      offscreen = in->trigger[i]->offscreenValue > 0;
    }
    else
      continue;
    c[i].show = (crosshairs & (1u << i)) && !offscreen;
  }
  PS5Menu::DrawGameOverlay(c, (float)xOffset / totalXRes, (float)yOffset / totalYRes,
                           (float)xRes / totalXRes, (float)yRes / totalYRes, corner);
}
#endif

bool BeginFrameVideo()
{
#ifdef SUPERMODEL_PS5_VULKAN
  PS5VkGameOverlay();
  // Model 3 draws into the screen's image itself (VkModel3)
  if (PS5VkModel3::Active())
    return PS5VkModel3::BeginFrame();
#endif
  return true;
}

void EndFrameVideo()
{
  // Show crosshairs for light gun games
#ifndef SUPERMODEL_PS5_VULKAN   // (no crosshairs in the Vulkan build yet)
  if (videoInputs)
    s_crosshair->Update(currentInputs, videoInputs, xOffset, yOffset, xRes, yRes);
#endif

#ifdef SUPERMODEL_PS5_MENU
  // In-game menu over the frame (the game is paused while it is open)
  if (PS5Menu::IsOpen())
  {
    PS5Menu::Context ctx;
    ctx.config = &s_runtime_config;
    ctx.iniPath = s_configFilePath;
    ctx.game = s_menuGame;
    ctx.saveSlot = &s_saveSlot;
    PS5Menu::Draw(ctx);
  }
#endif

  // Swap the buffers
#ifdef SUPERMODEL_PS5_VULKAN
  uint64_t swapStart = SDL_GetPerformanceCounter();
  if (PS5VkModel3::Active())
    PS5VkModel3::EndFrame();
  else
    PS5VkVideo::EndFrame();
  s_ps5SwapTicks += SDL_GetPerformanceCounter() - swapStart;
#elif defined(SUPERMODEL_PS5)
  uint64_t swapStart = SDL_GetPerformanceCounter();
  SDL_GL_SwapWindow(s_window);
  s_ps5SwapTicks += SDL_GetPerformanceCounter() - swapStart;
#else
  SDL_GL_SwapWindow(s_window);
#endif
}


/******************************************************************************
 Frame Timing
******************************************************************************/

static uint64_t s_perfCounterFrequency = 0;

static uint64_t GetDesiredRefreshRateMilliHz()
{
  // The refresh rate is expressed as mHz (millihertz -- Hz * 1000) in order to
  // be expressable as an integer. E.g.: 57.524 Hz -> 57524 mHz.
  float refreshRateHz = std::abs(s_runtime_config["RefreshRate"].ValueAs<float>());
  uint64_t refreshRateMilliHz = uint64_t(1000.0 * refreshRateHz);
  return refreshRateMilliHz;
}

static void SuperSleepUntil(const uint64_t target)
{
  uint64_t time = SDL_GetPerformanceCounter();

  // If we're ahead of the target, we're done
  if (time >= target)
  {
    return;
  }

  // Because OS sleep is not accurate,
  // we actually sleep until a maximum of 2 milliseconds are left.
  while (int64_t(target - time) * 1000 > 2 * int64_t(s_perfCounterFrequency))
  {
    SDL_Delay(1);
    time = SDL_GetPerformanceCounter();
  }

  // Spin until requested time
  int64_t remain;
  do
  {
    // according to all available processor documentation for x86 and arm,
    // spinning should pause the processor for a short while for better
    // power efficiency and (surprisingly) overall faster system performance
    #ifdef SDL_CPUPauseInstruction
    SDL_CPUPauseInstruction();
    #endif
    remain = target - SDL_GetPerformanceCounter();
  } while (remain > 0);
}


/******************************************************************************
 Main Program Loop
******************************************************************************/

// The players on a split screen of linked cabinets, 1 for a single machine
static unsigned SplitScreenPlayers(IEmulator *Emu)
{
  if (const CLinkedModel1 *linked = dynamic_cast<CLinkedModel1 *>(Emu))
    return linked->Players();
  if (const CLinkedSystem32 *linked = dynamic_cast<CLinkedSystem32 *>(Emu))
    return linked->Players();
  if (const CLinkedModel2 *linked = dynamic_cast<CLinkedModel2 *>(Emu))
    return linked->Players();
  if (const CLinkedModel3 *linked = dynamic_cast<CLinkedModel3 *>(Emu))
    return linked->Players();
  return 1;
}

// Whether the viewable area keeps the arcade's 4:3. On a split screen it is
// the whole display, and each machine's picture keeps it in its own part.
static bool KeepAspectRatio(IEmulator *Emu)
{
  return !s_runtime_config["Stretch"].ValueAs<bool>() && SplitScreenPlayers(Emu) == 1;
}

#ifndef SUPERMODEL_PS5_VULKAN
static IRender3D *CreateGLRender3D(const Game &game)
{
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
  if (!s_runtime_config["New3DEngine"].ValueAs<bool>())
    return new Legacy3D::CLegacy3D(s_runtime_config);
#endif
  // (Legacy renderer is not supported on Mac, always use new engine)
  return new New3D::CNew3D(s_runtime_config, game.name);
}
#endif

// Creates the 2D layer renderer that the emulator needs
static IRender2D *CreateRender2D(IEmulator *Emu)
{
  if (dynamic_cast<CLinkedModel1 *>(Emu) || dynamic_cast<CLinkedModel2 *>(Emu))
    return new CSplitRender(SplitScreenPlayers(Emu), s_runtime_config["Stretch"].ValueAs<bool>());
  if (dynamic_cast<CLinkedSystem32 *>(Emu))
    return new CSystem32Render();   // (all the screens in one image)
  if (CLinkedModel3 *linked = dynamic_cast<CLinkedModel3 *>(Emu))
  {
    const bool stretch = s_runtime_config["Stretch"].ValueAs<bool>();
#ifdef SUPERMODEL_PS5_VULKAN
    return PS5VkModel3::CreateSplit(s_runtime_config, Emu->GetGame().name, linked->Players(), stretch);
#else
    return CreateGLModel3Split(linked->Players(), stretch, s_runtime_config["WideScreen"].ValueAsDefault<bool>(false), []() -> IRender2D * { return new CRender2D(s_runtime_config); },
                               [Emu]() { return CreateGLRender3D(Emu->GetGame()); });
#endif
  }
#ifdef SUPERMODEL_PS5_VULKAN
  // Model 1, Model 2 and System 32, drawn on the CPU
  // (Graphics/Vulkan/VkSoftwareRenderers.cpp); Model 3 and the Pro-1000
  // aren't on Vulkan yet (Supermodel() turns them down first)
  if (dynamic_cast<CModel1 *>(Emu) || dynamic_cast<CModel2 *>(Emu))
    return new CModel1Render();
  if (dynamic_cast<CSystem32 *>(Emu))
    return new CSystem32Render();
  // Model 3: Graphics/Vulkan3D on the presenter's device (VkModel3)
  if (dynamic_cast<CModel3 *>(Emu))
    return PS5VkModel3::CreateRender2D(s_runtime_config);
  return nullptr;
#endif
  if (dynamic_cast<CPro1000 *>(Emu))
    return new CPro1000Render2D();
  if (dynamic_cast<CModel1 *>(Emu) || dynamic_cast<CModel2 *>(Emu))
    return new CModel1Render();
  if (dynamic_cast<CSystem32 *>(Emu))
    return new CSystem32Render();
  return new CRender2D(s_runtime_config);
}

// The Real3D renderer, for the emulators that have a Real3D (Model 3,
// Pro-1000). The others (Model 1, Model 2, System 32) get none.
static IRender3D *CreateRender3D(IEmulator *Emu)
{
  bool real3D = dynamic_cast<CModel3 *>(Emu) || dynamic_cast<CPro1000 *>(Emu);
#ifdef DEBUG
  real3D |= dynamic_cast<CModel3GraphicsState *>(Emu) != nullptr;
#endif
  if (!real3D)
    return nullptr;
#ifdef SUPERMODEL_PS5_VULKAN
  // Drawn through the Model 3 2D renderer just made (CreateRender2D).
  if (dynamic_cast<CModel3 *>(Emu))
    return PS5VkModel3::CreateRender3D(s_runtime_config, Emu->GetGame().name, nullptr);
  return nullptr;
#else
  return CreateGLRender3D(Emu->GetGame());
#endif
}

#ifdef SUPERMODEL_PS5_VULKAN
// The games on two screens side by side: the System Multi 32's, and the two
// System 32 boards of F1 Exhaust Note and Air Rescue (one screen each)
static bool TwoScreenGame(const Game &game)
{
  auto is = [&game](const char *name) { return game.name == name || game.parent == name; };
  return game.stepping == Game::Stepping::SYSTEM32_MULTI || is("f1en") || game.name.rfind("arescue", 0) == 0 || is("arescue");
}
#endif

#ifdef SUPERMODEL_DEBUGGER
int Supermodel(const Game &game, ROMSet *rom_set, IEmulator *Emu, CInputs *Inputs, COutputs *Outputs, std::shared_ptr<Debugger::CDebugger> Debugger)
{
  std::shared_ptr<CLogger> oldLogger;
#else
int Supermodel(const Game &game, ROMSet *rom_set, IEmulator *Emu, CInputs *Inputs, COutputs *Outputs)
{
#endif // SUPERMODEL_DEBUGGER
#ifdef SUPERMODEL_PS5_VULKAN
  // the G29 (PS5Wheel.h): looked for and used only in the games driven with a
  // wheel or handlebars
  PS5Wheel::SetActive((game.inputs & (Game::INPUT_VEHICLE | Game::INPUT_HARLEY)) != 0);
#endif
#ifdef SUPERMODEL_PS5
  // System 32 is 2D at 224 lines: supersampling only multiplies the work of
  // its sprite and mixer shaders (at 2x, Rad Mobile ran at 18 fps), so it is
  // drawn at the output resolution
  auto ps5Supersampling = [&game]() -> int
  {
    const int value = s_runtime_config["Supersampling"].ValueAs<int>();
#ifdef SUPERMODEL_PS5_VULKAN
    // The Vulkan renderers draw at the screen's size and scale their own
    // targets (Vulkan3D's RenderScale); the CPU-drawn systems don't supersample.
    (void)game;
    if (value > 1)
      printf("[ps5] Supersampling %d: not used by the Vulkan build\n", value);
    return 1;
#endif
    if (game.platform == Game::PLATFORM_SYSTEM32 && value > 1)
    {
      printf("[ps5] Supersampling %d ignored for System 32\n", value);
      return 1;
    }
    return value;
  };
  aaValue = ps5Supersampling();
#endif
  std::string initialState = s_runtime_config["InitStateFile"].ValueAs<std::string>();
  uint64_t    prevFPSTicks;
  unsigned    fpsFramesElapsed;
  bool        gameHasLightguns = false;
  bool        quit = false;
  bool        paused = false;
  bool        dumpTimings = false;

#ifdef SUPERMODEL_PS5_VULKAN
  if (dynamic_cast<CPro1000 *>(Emu))
  {
    ErrorLog("%s: the Real3D PRO-1000 isn't on the Vulkan build yet; play it with the OpenGL build (Supermodel PS5).", game.title.c_str());
    return 1;
  }
  // A game on two screens (the Multi 32's, and the dual-board F1 Exhaust Note
  // and Air Rescue): the left screen alone unless the in-game menu's Screens
  // chose both. Those whose second screen is another player's on a split
  // screen (OutRunners, Stadium Cross) show one screen for each player: when
  // linked, all of them (nothing to choose), and with one player the left one,
  // whatever was chosen before.
  const bool twoScreens = TwoScreenGame(game) && SplitScreenPlayers(Emu) == 1;
  const bool screenEach = CLinkedSystem32::MaxPlayers(game) > 0;
  PS5VkVideo::SetMulti32LeftOnly(twoScreens && (screenEach || PS5Ini::GetGlobal(s_configFilePath, "Multi32Screens") != "both"));
#endif
  // Initialize and load ROMs
  if (Result::OKAY != Emu->Init(game, *rom_set))
    return 1;
  *rom_set = ROMSet();  // free up this memory we won't need anymore

  // Customized music for games with MPEG boards
  MpegDec::LoadCustomTracks(s_musicXMLFilePath, game);

  // Load NVRAM
  LoadNVRAM(Emu);
#ifdef SUPERMODEL_PS5
  // the chosen country, before the game reads its settings; a game with no
  // NVRAM yet sets it up as it starts, and is set (and reset) once it has
  int countryWait = PS5ApplyCountry(Emu, true) == 0 ? 3600 : 0;
#endif

  // Set the video mode
  char baseTitleStr[128];
  char titleStr[128];
  totalXRes = xRes = s_runtime_config["XResolution"].ValueAs<unsigned>();
  totalYRes = yRes = s_runtime_config["YResolution"].ValueAs<unsigned>();
  snprintf(baseTitleStr, sizeof(baseTitleStr), "Supermodel - %s", game.title.c_str());
  SDL_SetWindowTitle(s_window, baseTitleStr);
  SDL_SetWindowSize(s_window, totalXRes, totalYRes);

  int xpos = s_runtime_config["WindowXPosition"].ValueAsDefault<int>(SDL_WINDOWPOS_CENTERED);
  int ypos = s_runtime_config["WindowYPosition"].ValueAsDefault<int>(SDL_WINDOWPOS_CENTERED);
  SDL_SetWindowPosition(s_window, xpos, ypos);

  if (s_runtime_config["BorderlessWindow"].ValueAs<bool>())
  {
    SDL_SetWindowBordered(s_window, SDL_FALSE);
  }

  // The window can be resized and maximized; the renderers follow its size
  // (see the main loop)
  SDL_SetWindowResizable(s_window, SDL_TRUE);

  SetFullScreenRefreshRate();

  bool fullscreen = s_runtime_config["FullScreen"].ValueAs<bool>();
  if (Result::OKAY != ResizeGLScreen(&xOffset, &yOffset ,&xRes, &yRes, &totalXRes, &totalYRes, KeepAspectRatio(Emu), fullscreen))
    return 1;

  // Info log GL information
  PrintGLInfo(false, true, false);

  // Initialize audio system
  SetAudioType(game.audio);
  if (Result::OKAY != OpenAudio(s_runtime_config))
    return 1;

  // Hide mouse if fullscreen, enable crosshairs for gun games
  Inputs->GetInputSystem()->SetMouseVisibility(!s_runtime_config["FullScreen"].ValueAs<bool>());
  gameHasLightguns = !!(game.inputs & (Game::INPUT_GUN1|Game::INPUT_GUN2));
  gameHasLightguns |= game.name == "lostwsga";
  currentInputs = game.inputs;
  if (gameHasLightguns)
    videoInputs = Inputs;
  else
    videoInputs = nullptr;

  // Frame timing
  s_perfCounterFrequency = SDL_GetPerformanceFrequency();
  uint64_t perfCountPerFrame = s_perfCounterFrequency * 1000 / GetDesiredRefreshRateMilliHz();
  uint64_t nextTime = 0;

  // Initialize the renderers
  SuperAA* superAA = new SuperAA(aaValue, CRTcolors);
  superAA->Init(totalXRes, totalYRes);  // pass actual frame sizes here
  IRender2D *Render2D = CreateRender2D(Emu);
  IRender3D *Render3D = CreateRender3D(Emu);

  UpscaleMode upscaleMode = (UpscaleMode)s_runtime_config["UpscaleMode"].ValueAs<int>();

#ifdef SUPERMODEL_PS5_MENU
  // Settings menu: WideScreen, WideBackground or Stretch changed. As for the
  // full screen toggle, the 2D renderer is made again and the 3D one
  // initialized again (which keeps its textures).
  bool menuPaused = false;
  unsigned coinFrames = 0;
  int coinPlayer = 0;   // whose coin: the touchpad's pad (players 2-4 where the cabinet has them)
  unsigned testFrames = 0;
  unsigned serviceFrames = 0;
  unsigned screenshotFrames = 0;
#ifdef SUPERMODEL_PS5_VULKAN
  int stationMenuWait = 0;   // L3+R3: frames drawn since the picture under the Station's menu was asked for
#endif
  auto rebuildRenderers = [&]() -> bool
  {
    #ifdef SUPERMODEL_PS5_VULKAN
    // Model 3's Vulkan 3D renderer draws through the 2D one: both are made again
    const bool remake3D = PS5VkModel3::Active();
    if (remake3D)
    {
      delete Render3D;
      Render3D = nullptr;
    }
    #endif
    delete Render2D;
    Render2D = nullptr;
    #ifdef SUPERMODEL_PS5_VULKAN
    PS5VkModel3::RenderersGone();
    #endif
    // supersampling and CRT colours belong to the final pass, which is made again
#ifdef SUPERMODEL_PS5
    aaValue = ps5Supersampling();
#else
    aaValue = s_runtime_config["Supersampling"].ValueAs<int>();
#endif
    CRTcolors = (CRTcolor)s_runtime_config["CRTcolors"].ValueAs<int>();
    upscaleMode = (UpscaleMode)s_runtime_config["UpscaleMode"].ValueAs<int>();
    delete superAA;
    superAA = new SuperAA(aaValue, CRTcolors);
    totalXRes = xRes = s_runtime_config["XResolution"].ValueAs<unsigned>();
    totalYRes = yRes = s_runtime_config["YResolution"].ValueAs<unsigned>();
    if (Result::OKAY != ResizeGLScreen(&xOffset, &yOffset, &xRes, &yRes, &totalXRes, &totalYRes, KeepAspectRatio(Emu), s_runtime_config["FullScreen"].ValueAs<bool>()))
      return false;
    superAA->Init(totalXRes, totalYRes);
    Render2D = CreateRender2D(Emu);
    #ifdef SUPERMODEL_PS5_VULKAN
    if (remake3D)
      Render3D = CreateRender3D(Emu);
    #endif
    if (Result::OKAY != Render2D->Init(xOffset * aaValue, yOffset * aaValue, xRes * aaValue, yRes * aaValue, totalXRes * aaValue, totalYRes * aaValue, superAA->GetTargetID(), upscaleMode))
      return false;
    if (Render3D && Result::OKAY != Render3D->Init(xOffset * aaValue, yOffset * aaValue, xRes * aaValue, yRes * aaValue, totalXRes * aaValue, totalYRes * aaValue, superAA->GetTargetID()))
      return false;
    Emu->AttachRenderers(Render2D, Render3D, superAA);
    printf("[ps5-menu] video: widescreen=%d widebg=%d stretch=%d ss=%d upscale=%d crt=%d\n", int(s_runtime_config["WideScreen"].ValueAs<bool>()),
           int(s_runtime_config["WideBackground"].ValueAs<bool>()), int(s_runtime_config["Stretch"].ValueAs<bool>()),
           aaValue, int(upscaleMode), int(CRTcolors));
    return true;
  };
  s_menuGame = &game;
  s_ps5ChangeGame = false;
  s_ps5Restart = false;
  s_ps5TestMenu = TestMenuOn(game);
  s_ps5TestMenuShown = 0;
  printf("[ps5-pad] %s: Enable Test Menu %s\n", game.name.c_str(), s_ps5TestMenu ? "on" : "off");
  PS5Menu::Close();
#endif

  if (Result::OKAY != Render2D->Init(xOffset*aaValue, yOffset*aaValue, xRes*aaValue, yRes*aaValue, totalXRes*aaValue, totalYRes*aaValue, superAA->GetTargetID(), upscaleMode))
    goto QuitError;
  if (Render3D && Result::OKAY != Render3D->Init(xOffset*aaValue, yOffset*aaValue, xRes*aaValue, yRes*aaValue, totalXRes*aaValue, totalYRes*aaValue, superAA->GetTargetID()))
    goto QuitError;

  Emu->AttachRenderers(Render2D,Render3D, superAA);

  // Reset emulator
  Emu->Reset();

  // Load initial save state if requested
  if (!initialState.empty())
    LoadState(Emu, initialState);

#ifdef SUPERMODEL_DEBUGGER
  // If debugger was supplied, set it as logger and attach it to system
  oldLogger = GetLogger();
  if (Debugger != NULL)
  {
    SetLogger(Debugger);
    Debugger->Attach();
  }
#endif // SUPERMODEL_DEBUGGER

  // Emulate!
#ifdef SUPERMODEL_PS5_VULKAN
  PS5VkVideo::BeginGameFrames(game.name.c_str(), double(s_runtime_config["RefreshRate"].ValueAs<float>()));
  PS5Menu::ShowGameHelp(float(s_runtime_config["GameHelpTime"].ValueAs<int>()), s_ps5TestMenu);   // 0: off
  // A gun game with a calibration in its test menu: how to use it, the first
  // time it starts (GunTips.h; GunTipsShown lists the games it was shown for)
  if (const PS5GunTips::Tip *tip = PS5GunTips::Find(game.name, game.parent))
  {
    const std::string shown = PS5Ini::GetGlobal(s_configFilePath, "GunTipsShown");
    if (!PS5GunTips::Listed(shown, tip->game))
    {
      PS5Menu::ShowTip(tip->title, std::vector<std::string>(tip->lines.begin(), tip->lines.end()));
      PS5Ini::SetGlobal(s_configFilePath, { { "GunTipsShown", "\"" + (shown.empty() ? std::string(tip->game) : shown + "," + tip->game) + "\"" } });
      printf("[ps5] %s: gun calibration tip shown\n", game.name.c_str());
    }
  }
  g_ps5PerfLog = s_runtime_config["PerfLog"].ValueAs<bool>();
#endif
  fpsFramesElapsed = 0;
  prevFPSTicks = SDL_GetPerformanceCounter();
  quit = false;
  paused = false;
  dumpTimings = false;
#ifdef DEBUG
  if (dynamic_cast<CModel3GraphicsState *>(Emu))
  {
    TestPolygonHeaderBits(Emu);
    quit = true;
  }
#endif
  while (!quit)
  {
#ifdef SUPERMODEL_PS5
    uint64_t ps5FrameStart = SDL_GetPerformanceCounter();
    {
      // The PS5 sets FTZ/DAZ on new threads; see whether anything (the driver)
      // turns them on again on this thread, which draws the 3D
      static int s_fpReports = 0;
      const unsigned csr = _mm_getcsr();
      if ((csr & 0x8040u) && s_fpReports < 5)
      {
        printf("[ps5-fp] main thread MXCSR %04x: FTZ/DAZ were on again, cleared\n", csr);
        s_fpReports++;
      }
      Thread::UseIEEEDenormals();
    }
#endif
    // Poll the inputs
    if (!Inputs->Poll(&game, xOffset, yOffset, xRes, yRes))
      quit = true;
#ifdef SUPERMODEL_PS5_VULKAN
    // the light guns: aimed with the DualSense's motion sensor (PS5Gyro.h)
    PS5Gyro::Apply(Inputs, game.inputs, s_configFilePath);   // (Desert Tank: the sticks, as mapped)
    if (PS5Gyro::MotionStick(game.name, game.parent))   // Star Wars Trilogy's flight stick, too
      PS5Gyro::ApplyStick(Inputs, s_configFilePath);
    // force feedback to the pads (stopped while paused or in the menu)
    PS5Gyro::FlushRumble(paused || PS5Menu::IsOpen());
    PS5Gyro::Triggers(s_runtime_config["TriggerEffects"].ValueAs<int>(), game.inputs);
    PS5Wheel::SetPaused(paused || PS5Menu::IsOpen());   // and none on the wheel
#endif

#ifdef SUPERMODEL_PS5_MENU
    // L3+R3 held: open or close the in-game menu, which pauses the game
    if (PS5Menu::TogglePressed())
    {
#ifdef SUPERMODEL_PS5_VULKAN
      // from the shelf: the Station's in-game menu, over the paused game's
      // picture (kept from the next frame drawn, below)
      if (s_ps5FromShelf && !PS5Menu::IsOpen())
      {
        if (!quit && !stationMenuWait)
        {
          if (!paused)
          {
            Emu->PauseThreads();
            SetAudioEnabled(false);
            paused = true;
          }
          menuPaused = true;
          PS5Vk::RequestGrab();
          stationMenuWait = 1;
        }
      }
      else
#endif
      if (PS5Menu::IsOpen())
        PS5Menu::Close();
      else if (!quit)
      {
        PS5Menu::Open();
        if (!paused)
        {
          Emu->PauseThreads();
          SetAudioEnabled(false);
          paused = true;
        }
        menuPaused = true;
      }
    }
    // What was chosen in the menu drawn last frame
    switch (PS5Menu::TakeAction())
    {
    case PS5Menu::Action::None:
      break;
    case PS5Menu::Action::InsertCoin:
      coinFrames = 8;
      break;
    case PS5Menu::Action::TestButton:
      testFrames = 8;
      break;
    case PS5Menu::Action::Screenshot:
      screenshotFrames = 3;   // once the menu is off the picture
      break;
    case PS5Menu::Action::SaveState:
      if (SaveState(Emu))
        PS5Menu::SetStatus(Util::Format() << "State saved to slot " << s_saveSlot);
      else
        PS5Menu::SetStatus("Could not save the state");
      break;
    case PS5Menu::Action::LoadState:
      if (LoadState(Emu))
        PS5Menu::Close();
      else
        PS5Menu::SetStatus(Util::Format() << "No usable saved state in slot " << s_saveSlot);
      break;
    case PS5Menu::Action::Reset:
      if (ResetOrRestart(Emu, game))
        quit = true;
      break;
    case PS5Menu::Action::ChangeGame:
      s_ps5ChangeGame = true;
      quit = true;
      break;
    case PS5Menu::Action::Quit:
      quit = true;
      break;
    case PS5Menu::Action::VideoChanged:
      if (!rebuildRenderers())
        goto QuitError;
      break;
    }
    // Menu closed: resume once Cross/Circle are up, so the game does not see them
#ifdef SUPERMODEL_PS5_VULKAN
    if (menuPaused && !PS5Menu::IsOpen() && !quit && !stationMenuWait && PS5Menu::ButtonsReleased())
#else
    if (menuPaused && !PS5Menu::IsOpen() && !quit && PS5Menu::ButtonsReleased())
#endif
    {
      Emu->ResumeThreads();
      SetAudioEnabled(true);
      paused = false;
      menuPaused = false;
    }
    // The touchpad inserts a coin. The board's test menu (D-pad down is
    // Service, the next item, and Cross is Test, select) is opened and left
    // from the in-game menu's Test menu
    if (!PS5Menu::IsOpen() && !paused)
    {
      const int pad = PS5Menu::TouchpadGesture();   // 1-4, 0: none
      if (pad)
      {
        coinFrames = 8;
        const int split = int(SplitScreenPlayers(Emu));
        coinPlayer = pad <= (split > 1 ? split : PS5GameButtons::Players(game.name, game.parent)) ? pad - 1 : 0;
      }
      // the G29's Enter (the red dial pressed), once let go: player 1's coin
      static bool s_enterWas = false;
      PS5Wheel::State wheel;
      const bool enter = PS5Wheel::Get(&wheel) && wheel.enter;
      if (s_enterWas && !enter)
      {
        coinFrames = 8;
        coinPlayer = 0;
        printf("[ps5-wheel] Enter: coin\n");
      }
      s_enterWas = enter;
    }
    // the G29's red dial turned: the force feedback's strength, 10 % a click,
    // shown on screen and on the wheel's lights, saved 2 s after the last click
    {
      static uint32_t s_saveAt = 0;
      const int steps = PS5Wheel::TakeDialSteps();
      if (steps && !PS5Menu::IsOpen())
      {
        // (10 % steps from wherever it was: 65 goes to 70 or 60)
        const int cur = PS5Wheel::ForceStrength();
        int pct = steps > 0 ? (cur / 10 + steps) * 10 : ((cur + 9) / 10 + steps) * 10;
        pct = std::max(0, std::min(100, pct));
        PS5Wheel::SetForceStrength(pct, false);
        PS5Menu::NotifyLive(pct ? "Wheel force feedback: " + std::to_string(pct) + " %" : std::string("Wheel force feedback: off"), 3.0f);
        s_saveAt = SDL_GetTicks() + 2000;
        if (!s_saveAt)
          s_saveAt = 1;
      }
      if (s_saveAt && (int32_t)(SDL_GetTicks() - s_saveAt) >= 0)
      {
        PS5Wheel::SetForceStrength(PS5Wheel::ForceStrength(), true);
        printf("[ps5-wheel] force feedback strength %d %%, saved\n", PS5Wheel::ForceStrength());
        s_saveAt = 0;
      }
    }
    // Enable Test Menu on for the game: a press of D-pad up is the board's
    // Test button and a press of D-pad down its Service button (each held for
    // a few frames of play); off, the D-pad presses neither
    {
      static bool s_upWas = false, s_downWas = false;
      // (read while paused too: one held as the menu closes isn't a press)
      const bool up = PS5Menu::PadButton(SDL_CONTROLLER_BUTTON_DPAD_UP);
      const bool down = PS5Menu::PadButton(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
      if (s_ps5TestMenu && !paused && up && !s_upWas)
      {
        testFrames = 8;
        printf("[ps5-pad] D-pad up: Test\n");
      }
      if (s_ps5TestMenu && !paused && down && !s_downWas)
      {
        serviceFrames = 8;
        printf("[ps5-pad] D-pad down: Service\n");
      }
      s_upWas = up;
      s_downWas = down;
    }
    // "Insert coin": coin 1 held for a few frames of play
    if (coinFrames && !paused)
    {
      Inputs->coin[coinPlayer]->value = 1;
      if (--coinFrames == 0)
        coinPlayer = 0;
    }
    // "Test menu": the Test button held for a few frames of play
    if (testFrames && !paused)
    {
      Inputs->test[0]->value = 1;
      testFrames--;
    }
    // the Service button the same way (D-pad down, Enable Test Menu)
    if (serviceFrames && !paused)
    {
      Inputs->service[0]->value = 1;
      serviceFrames--;
    }
    if (screenshotFrames && !paused && --screenshotFrames == 0)
    {
      Screenshot();
      PS5Menu::SetStatus("Screenshot saved");
    }
    if (countryWait && !paused && (--countryWait % 60) == 0)
    {
      const int r = PS5ApplyCountry(Emu, false);
      if (r)
        countryWait = 0;
      if (r == 2)
        Emu->Reset();
    }
#endif

#ifdef SUPERMODEL_PS5_VULKAN
    PS5VkVideo::PauseGameFrames(paused);
#endif
    // Render if paused, otherwise run a frame
    if (paused)
      Emu->RenderFrame();
    else
      Emu->RunFrame();
#ifdef SUPERMODEL_PS5_VULKAN
    // The Station's in-game menu, once the game's picture is kept (or a few
    // frames on without it): it shows until the player goes back to the game
    if (stationMenuWait)
    {
      PS5Station::MenuHost host;
      const bool grabbed = PS5Vk::TakeGrab(host.frame, host.width, host.height);
      if (grabbed || ++stationMenuWait > 10)
      {
        stationMenuWait = 0;
        if (!grabbed)
          printf("[ps5-menu] the game's picture wasn't kept: the menu shows over black\n");
        host.saveStates = Emu->SupportsSaveStates();
        host.inTest = false;   // (the D-pad is Test and Service with Enable Test Menu on)
        host.testMenu = s_ps5TestMenu;
        host.testMenuSet = [](bool on, void *user) { TestMenuSet(*((ButtonsHost *)user)->game, on); };
        const float pictureAspect = PS5VkVideo::PictureAspect();
        if (grabbed && PS5Vk::GrabPictureRect(host.gameX, host.gameY, host.gameW, host.gameH))
        {
          // where the kept frame's own picture was drawn: all of it, whatever
          // shape (the Multi 32's two screens) and however it was fitted
        }
        else if (pictureAspect > 0.0f && host.width > 0 && host.height > 0)
        {
          // a picture the presenter fits to the screen (the System 32's, the
          // Multi 32's two screens or its left one): where it put it
          const float screen = float(host.width) / float(host.height);
          host.gameW = pictureAspect < screen ? int(host.height * pictureAspect + 0.5f) : host.width;
          host.gameH = pictureAspect < screen ? host.height : int(host.width / pictureAspect + 0.5f);
          host.gameX = (host.width - host.gameW) / 2;
          host.gameY = (host.height - host.gameH) / 2;
        }
        else if (totalXRes && totalYRes)
        {
          host.gameX = int(uint64_t(xOffset) * host.width / totalXRes);
          host.gameY = int(uint64_t(yOffset) * host.height / totalYRes);
          host.gameW = int(uint64_t(xRes) * host.width / totalXRes);
          host.gameH = int(uint64_t(yRes) * host.height / totalYRes);
        }
        if (twoScreens)
        {
          host.screens = PS5VkVideo::Multi32LeftOnly() ? 1 : 2;
          static bool keepScreens;   // (for this game only)
          keepScreens = screenEach;
          host.screensSet = [](bool both, void *) {
            PS5VkVideo::SetMulti32LeftOnly(!both);
            if (!keepScreens)
              PS5Ini::SetGlobal(s_configFilePath, { { "Multi32Screens", both ? "both" : "left" } });
            printf("[ps5] two screens: %s\n", both ? "both" : "the left one");
          };
        }
        ButtonsHost buttons;
        buttons.emu = Emu;
        buttons.inputs = Inputs;
        buttons.game = &game;
        ListButtons(&buttons);
        host.user = &buttons;
        host.saveState = [](const char *path, void *user) { return SaveState(((ButtonsHost *)user)->emu, path); };
        host.loadState = [](const char *path, void *user) { return LoadState(((ButtonsHost *)user)->emu, path); };
        host.reset = [](void *user) { ResetOrRestart(((ButtonsHost *)user)->emu, *((ButtonsHost *)user)->game); };
        host.buttonCount = [](void *user) { return int(((ButtonsHost *)user)->list.size() + ((ButtonsHost *)user)->invert.size()); };
        host.buttonChoices = [](int i, void *user) {
          ButtonsHost *h = (ButtonsHost *)user;
          return i >= int(h->list.size()) && i < int(h->list.size() + h->invert.size()) ? 2 : 0;
        };
        host.buttonName = [](int i, void *user) -> const char * {
          ButtonsHost *h = (ButtonsHost *)user;
          if (i >= int(h->names.size()) && i < int(h->names.size() + h->invert.size()))
            return h->invert[i - h->names.size()] == 0 ? "Invert left/right" : "Invert up/down";
          if (i < 0 || i >= int(h->names.size()))
            return "";
          return h->names[i].c_str();
        };
        host.buttonGet = [](int i, void *user) {
          ButtonsHost *h = (ButtonsHost *)user;
          if (i >= int(h->list.size()) && i < int(h->list.size() + h->invert.size()))
            return InvertOn(*h->game, h->invert[i - h->list.size()], h->inputs) ? 1 : 0;
          return i < 0 || i >= int(h->list.size()) ? -1 : ButtonChoice(h->list[i]);
        };
        host.buttonSet = [](int i, int choice, void *user) {
          ButtonsHost *h = (ButtonsHost *)user;
          if (i >= int(h->list.size()) && i < int(h->list.size() + h->invert.size()))
          {
            // kept for the game, then its mappings made again with it
            const int axis = h->invert[i - h->list.size()];
            PS5Ini::SetSection(s_buttonsPath, h->game->name, { { axis == 0 ? "InvertX" : "InvertY", choice ? "1" : "0" } });
            h->inputs->LoadFromConfig(s_runtime_config);
            ApplyButtons(h->inputs, *h->game);
            return;
          }
          if (i < 0 || i >= int(h->list.size()) || choice < 0 || choice >= int(sizeof(kPadMappings) / sizeof(kPadMappings[0])))
            return;
          h->list[i]->SetMapping(kPadMappings[choice]);
          std::vector<std::pair<std::string, std::string>> saved =
            { { std::string("Input") + h->list[i]->id, std::string("\"") + kPadMappings[choice] + "\"" } };
          printf("[ps5-pad] %s: %s = %s\n", h->game->name.c_str(), h->list[i]->id, kPadMappings[choice]);
          // the other players' same button, on their pads
          for (int player = 2; player <= 4; player++)
          {
            const std::string other = PS5GameButtons::OtherPlayer(h->list[i]->id, player);
            std::shared_ptr<CInput> in2 = other.empty() ? nullptr : (*h->inputs)[other.c_str()];
            if (!in2 || !(in2->gameFlags & h->game->inputs))
              continue;
            std::string m = kPadMappings[choice];
            if (m.rfind("JOY1_", 0) == 0)
              m[3] = char('0' + player);
            in2->SetMapping(m.c_str());
            saved.push_back({ "Input" + other, "\"" + m + "\"" });
            printf("[ps5-pad] %s: %s = %s\n", h->game->name.c_str(), other.c_str(), m.c_str());
          }
          PS5Ini::SetSection(s_buttonsPath, h->game->name, saved);
        };
        host.buttonsReset = [](void *user) {
          ButtonsHost *h = (ButtonsHost *)user;
          PS5Ini::RemoveSection(s_buttonsPath, h->game->name);
          h->inputs->LoadFromConfig(s_runtime_config);
          ApplyButtons(h->inputs, *h->game);   // (a preset inversion)
          printf("[ps5-pad] %s: buttons back to the defaults\n", h->game->name.c_str());
        };
        PS5Wheel::SetPaused(true);   // no force on the wheel while the menu is up (it drives the menu)
        const PS5Station::MenuResult r = PS5Station::Menu(host);
        if (s_ps5TestMenuShown)
          s_ps5TestMenuShown = SDL_GetTicks() ? SDL_GetTicks() : 1;   // (its hint from when the game goes on)
        {
          const PS5Station::Look look = PS5Station::GetLook();   // (its theme may have changed there)
          PS5Menu::SetLook(look.fontRegular, look.pill, look.text, look.focus);
        }
        switch (r.action)
        {
        case PS5Station::MenuAction::Quit:
          s_ps5ChangeGame = true;   // back to the shelf
          quit = true;
          break;
        case PS5Station::MenuAction::Coin:
          coinFrames = 8;
          break;
        case PS5Station::MenuAction::Test:
          testFrames = 8;   // the board's Test button
          break;
        case PS5Station::MenuAction::Resume:
          break;
        }
        if (s_ps5Restart)
          quit = true;   // Reset, with another number of players
        if (r.settingsChanged && !quit && !rebuildRenderers())
          goto QuitError;
        // resumed below once Cross and Circle are up (menuPaused)
      }
    }
#endif
#ifdef SUPERMODEL_PS5
    uint64_t ps5RunEnd = SDL_GetPerformanceCounter();
#endif

#ifdef SUPERMODEL_PS5
    // The PS button can close the app without Supermodel's exit path, so
    // save NVRAM (EEPROM and backup RAM) every 10 seconds of emulation.
    {
      static unsigned s_nvramFrames = 0;
      if (!paused && ++s_nvramFrames >= 600)
      {
        s_nvramFrames = 0;
        AutosaveNVRAM(Emu);
      }
    }
#endif

    // Window resized or maximized: when its new size has stayed the same for
    // a few frames (not every step of a drag), the renderers are created
    // again for it, as when toggling full screen
    if (!s_runtime_config["FullScreen"].ValueAs<bool>())
    {
      static int s_resizeW = 0, s_resizeH = 0, s_resizeFrames = 0;
      int w = 0, h = 0;
      SDL_GetWindowSize(s_window, &w, &h);
      if (w <= 0 || h <= 0 || (unsigned(w) == totalXRes && unsigned(h) == totalYRes))
        s_resizeFrames = 0;
      else if (w != s_resizeW || h != s_resizeH)
      {
        s_resizeW = w;
        s_resizeH = h;
        s_resizeFrames = 0;
      }
      else if (++s_resizeFrames >= 3)
      {
        s_resizeFrames = 0;
        if (!paused)
          Emu->PauseThreads();

        #ifdef SUPERMODEL_PS5_VULKAN
        // Model 3's Vulkan 3D renderer draws through the 2D one: both are made again
        const bool remake3D = PS5VkModel3::Active();
        if (remake3D)
        {
          delete Render3D;
          Render3D = nullptr;
        }
        #endif
        delete Render2D;
        Render2D = nullptr;
        #ifdef SUPERMODEL_PS5_VULKAN
        PS5VkModel3::RenderersGone();
        #endif

        totalXRes = xRes = unsigned(w);
        totalYRes = yRes = unsigned(h);
        if (Result::OKAY != SetGLGeometry(&xOffset, &yOffset, &xRes, &yRes, &totalXRes, &totalYRes, KeepAspectRatio(Emu)))
          goto QuitError;

        superAA->Init(totalXRes, totalYRes);
        Render2D = CreateRender2D(Emu);
        #ifdef SUPERMODEL_PS5_VULKAN
        if (remake3D)
          Render3D = CreateRender3D(Emu);
        #endif
        if (Result::OKAY != Render2D->Init(xOffset * aaValue, yOffset * aaValue, xRes * aaValue, yRes * aaValue, totalXRes * aaValue, totalYRes * aaValue, superAA->GetTargetID(), upscaleMode))
          goto QuitError;
        if (Render3D && Result::OKAY != Render3D->Init(xOffset * aaValue, yOffset * aaValue, xRes * aaValue, yRes * aaValue, totalXRes * aaValue, totalYRes * aaValue, superAA->GetTargetID()))
          goto QuitError;
        Emu->AttachRenderers(Render2D, Render3D, superAA);

        if (!paused)
          Emu->ResumeThreads();
        else
          Emu->RenderFrame();   // paused: show the frame at the new size
      }
    }

#ifdef SUPERMODEL_DEBUGGER
    bool processUI = true;
    if (Debugger != NULL)
    {
      Debugger->Poll();

      // Check if debugger requests exit or pause
      if (Debugger->CheckExit())
      {
        quit = true;
        processUI = false;
      }
      else if (Debugger->CheckPause())
      {
        paused = true;
        processUI = false;
      }
    }
    if (processUI)
    {
#endif // SUPERMODEL_DEBUGGER

    // Check UI controls
#ifdef SUPERMODEL_PS5
    static bool s_ps5WatchAdded = false;
    if (!s_ps5WatchAdded)
    {
      SDL_AddEventWatch(PS5EventWatch, nullptr);
      s_ps5WatchAdded = true;
    }
#endif
#ifdef SUPERMODEL_PS5_MENU
    if (menuPaused)
    {
      // the menu has the controller: no UI shortcuts
    }
    else
#endif
    if (Inputs->uiExit->Pressed())
    {
      // Quit emulator
      quit = true;
    }
    else if (Inputs->uiReset->Pressed())
    {
      if (!paused)
      {
        Emu->PauseThreads();
        SetAudioEnabled(false);
      }

      // Reset emulator
      Emu->Reset();

#ifdef SUPERMODEL_DEBUGGER
      // If debugger was supplied, reset it too
      if (Debugger != NULL)
        Debugger->Reset();
#endif // SUPERMODEL_DEBUGGER

      if (!paused)
      {
        Emu->ResumeThreads();
        SetAudioEnabled(true);
      }

      puts("Emulator reset.");
    }
    else if (Inputs->uiPause->Pressed())
    {
      // Toggle emulator paused flag
      paused = !paused;

      if (paused)
      {
        Emu->PauseThreads();
        SetAudioEnabled(false);
        snprintf(titleStr, sizeof(titleStr), "%s (Paused)", baseTitleStr);
        SDL_SetWindowTitle(s_window, titleStr);
      }
      else
      {
        Emu->ResumeThreads();
        SetAudioEnabled(true);
        SDL_SetWindowTitle(s_window, baseTitleStr);
      }

      // Send paused value as output
      if (Outputs != NULL)
        Outputs->SetValue(OutputPause, paused);
    }
    else if (Inputs->uiFullScreen->Pressed())
    {
      // Toggle emulator fullscreen
      s_runtime_config.Get("FullScreen").SetValue(!s_runtime_config["FullScreen"].ValueAs<bool>());

      // Delete renderers and recreate them afterwards since GL context will most likely be lost when switching from/to fullscreen
      #ifdef SUPERMODEL_PS5_VULKAN
      // Model 3's Vulkan 3D renderer draws through the 2D one: both are made again
      const bool remake3D = PS5VkModel3::Active();
      if (remake3D)
      {
        delete Render3D;
        Render3D = nullptr;
      }
      #endif
      delete Render2D;
      Render2D = nullptr;
      #ifdef SUPERMODEL_PS5_VULKAN
      PS5VkModel3::RenderersGone();
      #endif

      // Resize screen
      totalXRes = xRes = s_runtime_config["XResolution"].ValueAs<unsigned>();
      totalYRes = yRes = s_runtime_config["YResolution"].ValueAs<unsigned>();
      bool fullscreenc = s_runtime_config["FullScreen"].ValueAs<bool>();
      if (Result::OKAY != ResizeGLScreen(&xOffset,&yOffset,&xRes,&yRes,&totalXRes,&totalYRes,KeepAspectRatio(Emu),fullscreenc))
        goto QuitError;

      // Recreate renderers and attach to the emulator
      superAA->Init(totalXRes, totalYRes);
      Render2D = CreateRender2D(Emu);
      #ifdef SUPERMODEL_PS5_VULKAN
      if (remake3D)
        Render3D = CreateRender3D(Emu);
      #endif

      if (Result::OKAY != Render2D->Init(xOffset * aaValue, yOffset * aaValue, xRes * aaValue, yRes * aaValue, totalXRes * aaValue, totalYRes * aaValue, superAA->GetTargetID(), upscaleMode))
        goto QuitError;
      if (Render3D && Result::OKAY != Render3D->Init(xOffset * aaValue, yOffset * aaValue, xRes * aaValue, yRes * aaValue, totalXRes * aaValue, totalYRes * aaValue, superAA->GetTargetID()))
        goto QuitError;

      Emu->AttachRenderers(Render2D, Render3D, superAA);

      Inputs->GetInputSystem()->SetMouseVisibility(!s_runtime_config["FullScreen"].ValueAs<bool>());
    }
    else if (Inputs->uiSaveState->Pressed())
    {
      if (!paused)
      {
        Emu->PauseThreads();
        SetAudioEnabled(false);
      }

      // Save game state
      SaveState(Emu);

      if (!paused)
      {
        Emu->ResumeThreads();
        SetAudioEnabled(true);
      }
    }
    else if (Inputs->uiChangeSlot->Pressed())
    {
      // Change save slot
      ++s_saveSlot;
      s_saveSlot %= 10; // clamp to [0,9]
      printf("Save slot: %d\n", s_saveSlot);
    }
    else if (Inputs->uiLoadState->Pressed())
    {
      if (!paused)
      {
        Emu->PauseThreads();
        SetAudioEnabled(false);
      }

      // Load game state
      LoadState(Emu);

#ifdef SUPERMODEL_DEBUGGER
      // If debugger was supplied, reset it after loading state
      if (Debugger != NULL)
        Debugger->Reset();
#endif // SUPERMODEL_DEBUGGER

      if (!paused)
      {
        Emu->ResumeThreads();
        SetAudioEnabled(true);
      }
    }
    else if (Inputs->uiMusicVolUp->Pressed())
    {
      // Increase music volume by 10%
      if (Emu->GetGame().mpeg_board != Game::MPEG_BOARD_NONE)
      {
        int vol = (std::min)(200, s_runtime_config["MusicVolume"].ValueAs<int>() + 10);
        s_runtime_config.Get("MusicVolume").SetValue(vol);
        printf("Music volume: %d%%", vol);
        if (200 == vol)
          puts(" (maximum)");
        else
          printf("\n");
      }
      else
        puts("This game does not have an MPEG music board.");
    }
    else if (Inputs->uiMusicVolDown->Pressed())
    {
      // Decrease music volume by 10%
      if (Emu->GetGame().mpeg_board != Game::MPEG_BOARD_NONE)
      {
        int vol = (std::max)(0, s_runtime_config["MusicVolume"].ValueAs<int>() - 10);
        s_runtime_config.Get("MusicVolume").SetValue(vol);
        printf("Music volume: %d%%", vol);
        if (0 == vol)
          puts(" (muted)");
        else
          printf("\n");
      }
      else
        puts("This game does not have an MPEG music board.");
    }
    else if (Inputs->uiSoundVolUp->Pressed())
    {
      // Increase sound volume by 10%
    int vol = (std::min)(200, s_runtime_config["SoundVolume"].ValueAs<int>() + 10);
      s_runtime_config.Get("SoundVolume").SetValue(vol);
      printf("Sound volume: %d%%", vol);
      if (200 == vol)
        puts(" (maximum)");
      else
        printf("\n");
    }
    else if (Inputs->uiSoundVolDown->Pressed())
    {
      // Decrease sound volume by 10%
      int vol = (std::max)(0, s_runtime_config["SoundVolume"].ValueAs<int>() - 10);
      s_runtime_config.Get("SoundVolume").SetValue(vol);
      printf("Sound volume: %d%%", vol);
      if (0 == vol)
        puts(" (muted)");
      else
        printf("\n");
    }
#ifdef SUPERMODEL_DEBUGGER
    else if (Inputs->uiDumpInpState->Pressed())
    {
      // Dump input states
      Inputs->DumpState(&game);
    }
    else if (Inputs->uiDumpTimings->Pressed())
    {
      dumpTimings = !dumpTimings;
    }
#endif
    else if (Inputs->uiSelectCrosshairs->Pressed() && gameHasLightguns)
    {
      int crosshairs = (s_runtime_config["Crosshairs"].ValueAs<unsigned>() + 1) & 3;
      s_runtime_config.Get("Crosshairs").SetValue(crosshairs);
      switch (crosshairs)
      {
      case 0: puts("Crosshairs disabled.");             break;
      case 3: puts("Crosshairs enabled.");              break;
      case 1: puts("Showing Player 1 crosshair only."); break;
      case 2: puts("Showing Player 2 crosshair only."); break;
      }
    }
    else if (Inputs->uiClearNVRAM->Pressed())
    {
      // Clear NVRAM
      Emu->ClearNVRAM();
      puts("NVRAM cleared.");
    }
    else if (Inputs->uiToggleFrLimit->Pressed())
    {
      // Toggle frame limiting
      s_runtime_config.Get("Throttle").SetValue(!s_runtime_config["Throttle"].ValueAs<bool>());
      printf("Frame limiting: %s\n", s_runtime_config["Throttle"].ValueAs<bool>() ? "On" : "Off");
    }
    else if (Inputs->uiScreenshot->Pressed())
    {
      // Make a screenshot
      Screenshot();
    }
#ifdef SUPERMODEL_DEBUGGER
      else if (Debugger != NULL && Inputs->uiEnterDebugger->Pressed())
      {
        // Break execution and enter debugger
        Debugger->ForceBreak(true);
      }
    }
#endif // SUPERMODEL_DEBUGGER

    // Refresh rate (frame limiting)
    if (paused || s_runtime_config["Throttle"].ValueAs<bool>())
    {
        SuperSleepUntil(nextTime);
#ifdef SUPERMODEL_PS5
        // a fixed cadence, without each frame's sleep overshoot adding up (57.524 Hz must be exact for VRR);
        // more than a frame behind (a pause, a slow frame), it starts again from now
        uint64_t nowTicks = SDL_GetPerformanceCounter();
        nextTime = (nextTime && nowTicks < nextTime + perfCountPerFrame) ? nextTime + perfCountPerFrame : nowTicks + perfCountPerFrame;
#else
        nextTime = SDL_GetPerformanceCounter() + perfCountPerFrame;
#endif
    }

#ifdef SUPERMODEL_PS5
    // Performance log: every 2 seconds, one line in console.txt with the frame
    // rate and where each frame's time went (averages, and worst frame).
    {
      static uint64_t s_start = 0, s_frames = 0, s_run = 0, s_swap = 0, s_rest = 0, s_worst = 0;
      static uint64_t s_ppc = 0, s_render = 0, s_snd = 0, s_m3frame = 0, s_lines = 0;
      uint64_t now = SDL_GetPerformanceCounter();
      if (s_start == 0)
        s_start = now;
      uint64_t total = now - ps5FrameStart;
      s_frames++;
      s_run += ps5RunEnd - ps5FrameStart;
      s_swap += s_ps5SwapTicks;
      s_rest += now - ps5RunEnd;
      s_ps5SwapTicks = 0;
      // the worst frame's own breakdown, to tell what a drop was
      static uint64_t s_prevSections[10], s_worstSections[10];
      static FrameTimings s_worstTimings;
      static uint64_t s_worstRun = 0;
      FrameTimings t = {};
      CModel3 *M3 = dynamic_cast<CModel3 *>(Emu);
      CLinkedModel3 *L3 = dynamic_cast<CLinkedModel3 *>(Emu);
      if (M3 || L3)
      {
        t = M3 ? M3->GetTimings() : L3->GetTimings();
        s_ppc += t.ppcTicks;
        s_render += t.renderTicks;
        s_snd += t.sndTicks;
        s_m3frame += t.frameTicks;
      }
      // Model 2: where its frame went (microseconds), summed like the above
      static uint64_t s_m2[10];
      CModel2 *M2 = dynamic_cast<CModel2 *>(Emu);
      CLinkedModel2 *L2 = dynamic_cast<CLinkedModel2 *>(Emu);   // (its i960: all the machines' boards, side by side)
      if (M2 || L2)
      {
        const CModel2::Timings &m = M2 ? M2->GetTimings() : L2->GetTimings();
        const uint64_t v[10] = { m.i960, m.copro, m.tiles, m.geo, m.build, m.sound, m.render, m.frame, m.i960Runs, m.coproRuns };
        for (int i = 0; i < 10; i++)
          s_m2[i] += v[i];
      }
      // System 32: the same (microseconds)
      static uint64_t s_s32[7];
      if (CLinkedSystem32 *linked = dynamic_cast<CLinkedSystem32 *>(Emu))   // (its v60: all the machines' boards, side by side)
      {
        const auto &m = linked->GetTimings();
        const uint64_t v[7] = { m.boards, 0, 0, 0, m.sound, m.render, m.frame };
        for (int i = 0; i < 7; i++)
          s_s32[i] += v[i];
      }
      if (CSystem32 *S32 = dynamic_cast<CSystem32 *>(Emu))
      {
        const CSystem32::Timings &m = S32->GetTimings();
        const uint64_t v[7] = { m.v60, m.sound, m.sprites, m.video, m.audio, m.render, m.frame };
        for (int i = 0; i < 7; i++)
          s_s32[i] += v[i];
      }
      if (total > s_worst)
      {
        s_worst = total;
        s_worstTimings = t;
        s_worstRun = ps5RunEnd - ps5FrameStart;
        for (int i = 0; i < 10; i++)
          s_worstSections[i] = g_ps5RenderSectionUs[i] - s_prevSections[i];
      }
      memcpy(s_prevSections, g_ps5RenderSectionUs, sizeof(s_prevSections));
      if (now - s_start >= 2 * s_perfCounterFrequency && s_frames && !paused)
      {
        double ms = 1000.0 / double(s_perfCounterFrequency);
        double n = double(s_frames);
        if (g_ps5PerfLog)
        printf("[ps5-perf] fps=%.1f frame=%.1fms (run %.1f incl. swap %.1f, throttle/other %.1f) worst=%.1fms"
               " | m3 ppc=%.1f render=%.1f snd=%.1f frame=%.1f ms | vsync=%d throttle=%d mt=%d gpumt=%d\n",
               n / (double(now - s_start) * ms / 1000.0), double(now - s_start) * ms / n,
               double(s_run) * ms / n, double(s_swap) * ms / n, double(s_rest) * ms / n, double(s_worst) * ms,
               s_ppc / n, s_render / n, s_snd / n, s_m3frame / n,
               int(s_runtime_config["VSync"].ValueAs<bool>()), int(s_runtime_config["Throttle"].ValueAs<bool>()),
               int(s_runtime_config["MultiThreaded"].ValueAs<bool>()), int(s_runtime_config["GPUMultiThreaded"].ValueAs<bool>()));
        if (g_ps5PerfLog)
        printf("[ps5-render] ms/frame: 2d-begin=%.1f 3d-begin=%.1f 2d-pre=%.1f 2d-bottom=%.1f 3d-render=%.1f"
               " 2d-top=%.1f 3d-end=%.1f 2d-end=%.1f aa=%.1f swap=%.1f\n",
               g_ps5RenderSectionUs[0] / n / 1000.0, g_ps5RenderSectionUs[1] / n / 1000.0,
               g_ps5RenderSectionUs[2] / n / 1000.0, g_ps5RenderSectionUs[3] / n / 1000.0,
               g_ps5RenderSectionUs[4] / n / 1000.0, g_ps5RenderSectionUs[5] / n / 1000.0,
               g_ps5RenderSectionUs[6] / n / 1000.0, g_ps5RenderSectionUs[7] / n / 1000.0,
               g_ps5RenderSectionUs[8] / n / 1000.0, g_ps5RenderSectionUs[9] / n / 1000.0);
        if (g_ps5PerfLog)
        printf("[ps5-worst] frame=%.1f run=%.1f | m3 ppc=%.1f render=%.1f snd=%.1f | 2d-pre=%.1f 2d-bottom=%.1f 3d-render=%.1f 2d-top=%.1f aa=%.1f ms\n",
               double(s_worst) * ms, double(s_worstRun) * ms, double(s_worstTimings.ppcTicks), double(s_worstTimings.renderTicks), double(s_worstTimings.sndTicks),
               s_worstSections[2] / 1000.0, s_worstSections[3] / 1000.0, s_worstSections[4] / 1000.0, s_worstSections[5] / 1000.0, s_worstSections[8] / 1000.0);
        if (g_ps5PerfLog && (M2 || L2))
          printf("[ps5-m2] ms/frame: i960=%.2f copro=%.2f tiles=%.2f geo=%.2f build=%.2f sound=%.2f render=%.2f frame=%.2f | runs/frame i960=%.0f copro=%.0f\n",
                 s_m2[0] / n / 1000.0, s_m2[1] / n / 1000.0, s_m2[2] / n / 1000.0, s_m2[3] / n / 1000.0, s_m2[4] / n / 1000.0,
                 s_m2[5] / n / 1000.0, s_m2[6] / n / 1000.0, s_m2[7] / n / 1000.0, s_m2[8] / n, s_m2[9] / n);
        if (g_ps5PerfLog && (dynamic_cast<CSystem32 *>(Emu) || dynamic_cast<CLinkedSystem32 *>(Emu)))
          printf("[ps5-s32] ms/frame: v60=%.2f sound=%.2f sprites=%.2f video=%.2f audio=%.2f render=%.2f frame=%.2f\n",
                 s_s32[0] / n / 1000.0, s_s32[1] / n / 1000.0, s_s32[2] / n / 1000.0, s_s32[3] / n / 1000.0,
                 s_s32[4] / n / 1000.0, s_s32[5] / n / 1000.0, s_s32[6] / n / 1000.0);
        memset(s_s32, 0, sizeof(s_s32));
        memset(s_m2, 0, sizeof(s_m2));
        memset(g_ps5RenderSectionUs, 0, sizeof(g_ps5RenderSectionUs));
        memset(s_prevSections, 0, sizeof(s_prevSections));
        if (ps5_driver_wait_sites)
        {
          static unsigned long long s_prevNs[4], s_prevN[4];
          unsigned long long ns[4], cnt[4];
          ps5_driver_wait_sites(ns, cnt);
          if (g_ps5PerfLog)
          printf("[ps5-wait] ms/frame: retire=%.2f (%llu) frame=%.2f (%llu) flip=%.2f (%llu) collect=%.2f (%llu)\n",
                 (ns[0] - s_prevNs[0]) / 1e6 / n, cnt[0] - s_prevN[0], (ns[1] - s_prevNs[1]) / 1e6 / n, cnt[1] - s_prevN[1],
                 (ns[2] - s_prevNs[2]) / 1e6 / n, cnt[2] - s_prevN[2], (ns[3] - s_prevNs[3]) / 1e6 / n, cnt[3] - s_prevN[3]);
          memcpy(s_prevNs, ns, sizeof(ns));
          memcpy(s_prevN, cnt, sizeof(cnt));
        }
        if (s_lines == 0)
        {
#ifdef SUPERMODEL_PS5_VULKAN
          printf("[ps5-output] Vulkan %dx%d at %.3f Hz, emulating at %.3f Hz\n", PS5VkVideo::ScreenWidth(), PS5VkVideo::ScreenHeight(),
                 PS5VkVideo::DisplayHz(), double(s_runtime_config["RefreshRate"].ValueAs<float>()));
#else
          // the output rate the console accepted (120 = VRR-capable output)
          typedef EGLBoolean (*GetMode)(EGLDisplay, EGLint *, EGLint *, EGLint *);
          GetMode getMode = (GetMode)eglGetProcAddress("eglGetDisplayModePS5");
          EGLint w = 0, h = 0, hz = 0;
          if (getMode && getMode(eglGetDisplay(EGL_DEFAULT_DISPLAY), &w, &h, &hz))
            printf("[ps5-output] %dx%d at %d Hz, emulating at %.3f Hz\n", w, h, hz, double(s_runtime_config["RefreshRate"].ValueAs<float>()));
          else
            printf("[ps5-output] fixed 60 Hz driver, emulating at %.3f Hz\n", double(s_runtime_config["RefreshRate"].ValueAs<float>()));
#endif
        }
        fflush(stdout);
        s_start = now;
        s_frames = s_run = s_swap = s_rest = s_worst = 0;
        s_ppc = s_render = s_snd = s_m3frame = 0;
        s_lines++;
      }
    }
#endif

    // Measure frame rate
    uint64_t currentFPSTicks = SDL_GetPerformanceCounter();
    if (s_runtime_config["ShowFrameRate"].ValueAs<bool>())
    {
      fpsFramesElapsed += 1;
      uint64_t measurementTicks = currentFPSTicks - prevFPSTicks;
      if (measurementTicks >= s_perfCounterFrequency) // update FPS every 1 second (s_perfCounterFrequency is how many perf ticks in one second)
      {
        double fps = double(fpsFramesElapsed) / (double(measurementTicks) / double(s_perfCounterFrequency));
        snprintf(titleStr, sizeof(titleStr), "%s - %1.3f FPS%s", baseTitleStr, fps, paused ? " (Paused)" : "");
        SDL_SetWindowTitle(s_window, titleStr);
        prevFPSTicks = currentFPSTicks;   // reset tick count
        fpsFramesElapsed = 0;             // reset frame count
      }
    }

    if (dumpTimings && !paused)
    {
      if (CModel3 *M = dynamic_cast<CModel3 *>(Emu))
        M->DumpTimings();
      else if (CPro1000 *P = dynamic_cast<CPro1000 *>(Emu))
        P->DumpTimings();
    }
  }

  // Make sure all threads are paused before shutting down
  Emu->PauseThreads();
#ifdef SUPERMODEL_PS5_VULKAN
  PS5VkVideo::EndGameFrames();
#endif

#ifdef SUPERMODEL_DEBUGGER
  // If debugger was supplied, detach it from system and restore old logger
  if (Debugger != NULL)
  {
    Debugger->Detach();
    SetLogger(oldLogger);
  }
#endif // SUPERMODEL_DEBUGGER

#ifdef SUPERMODEL_PS5_VULKAN
  PS5Gyro::FlushRumble(true);   // the motors stopped as the game ends
  PS5Gyro::Triggers(0, 0);      // and the triggers back to normal
  PS5Wheel::SetActive(false);   // the wheel let go of until a game that uses it
#endif

  // Save NVRAM
#ifdef SUPERMODEL_PS5
  WaitNVRAMWriter();
#endif
  SaveNVRAM(Emu);

  // Close audio
  CloseAudio();

  // Shut down renderers
  delete Render3D;   // (Model 3's Vulkan 3D renderer draws through the 2D one)
  delete Render2D;
#ifdef SUPERMODEL_PS5_VULKAN
  PS5VkModel3::RenderersGone();
#endif
  delete superAA;

  return 0;

  // Quit with an error
QuitError:
  delete Render3D;   // (Model 3's Vulkan 3D renderer draws through the 2D one)
  delete Render2D;
#ifdef SUPERMODEL_PS5_VULKAN
  PS5VkModel3::RenderersGone();
#endif
  delete superAA;

  return 1;
}


/******************************************************************************
 Entry Point and Command Line Processing
******************************************************************************/

// Configuration file is generated whenever it is not present. We no longer
// distribute it with Supermodel to make it easier to upgrade Supermodel from
// .zip archives without accidentally overwriting the configuration.
static void WriteDefaultConfigurationFileIfNotPresent()
{
    // Test whether file exists by opening it
    FILE* fp = fopen(s_configFilePath.c_str(), "r");
    if (fp)
    {
        fclose(fp);
        return;
    }

    // Write config
    fp = fopen(s_configFilePath.c_str(), "w");
    if (!fp)
    {
        ErrorLog("Unable to write default configuration file to %s", s_configFilePath.c_str());
        return;
    }
    fputs(DefaultConfigFileContents().c_str(), fp);
    fclose(fp);
    InfoLog("Wrote default configuration file to %s", s_configFilePath.c_str());
}

// Create and configure inputs
static Result ConfigureInputs(CInputs *Inputs, Util::Config::Node *fileConfig, Util::Config::Node *runtimeConfig, const Game &game, bool configure)
{
  Inputs->LoadFromConfig(*runtimeConfig);

  // If the user wants to configure the inputs, do that now
  if (configure)
  {
    std::string title("Supermodel - ");
    if (game.name.empty())
      title.append("Configuring Default Inputs...");
    else
      title.append(Util::Format() << "Configuring Inputs for: " << game.title);
    SDL_SetWindowTitle(s_window, title.c_str());

    // Extract the relevant INI section (which will be the global section if no
    // game was specified, otherwise the game's node) in the file config, which
    // will be written back to disk
    Util::Config::Node *fileConfigRoot = game.name.empty() ? fileConfig : fileConfig->TryGet(game.name);
    if (fileConfigRoot == nullptr)
    {
      fileConfigRoot = &fileConfig->Add(game.name);
    }

    // Configure the inputs
    if (Inputs->ConfigureInputs(game, xOffset, yOffset, xRes, yRes))
    {
      // Write input configuration and input system settings to config file
      Inputs->StoreToConfig(fileConfigRoot);
      Util::Config::WriteINIFile(s_configFilePath, *fileConfig, TimestampedConfigFileComment("Updated from input configuration."));

      // Also save to runtime configuration in case we proceed and play
      Inputs->StoreToConfig(runtimeConfig);
    }
    else
      puts("Configuration aborted...");
    puts("");
  }

  return Result::OKAY;
}

// Print game list
static void PrintGameList(const std::string &xml_file, const std::map<std::string, Game> &games)
{
  if (games.empty())
  {
    puts("No games defined.");
    return;
  }
  printf("Games defined in %s:\n", xml_file.c_str());
  puts("");
  puts("    ROM Set          Title");
  puts("    -------          -----");
  for (auto &v: games)
  {
    const Game &game = v.second;
    printf("    %s", game.name.c_str());
    for (size_t i = game.name.length(); i < 10; i++)  // pad for alignment
      printf(" ");
    if (!game.version.empty())
      printf("       %s (%s)\n", game.title.c_str(), game.version.c_str());
    else
      printf("       %s\n", game.title.c_str());
  }
}

static void LogConfig(const Util::Config::Node &config)
{
  InfoLog("Runtime configuration:");
  for (auto &child: config)
  {
    if (child.Empty())
      InfoLog("  %s=<empty>", child.Key().c_str());
    else
      InfoLog("  %s=%s", child.Key().c_str(), child.ValueAs<std::string>().c_str());
  }
  InfoLog("");
}

Util::Config::Node DefaultConfig()
{
  Util::Config::Node config("Global");

  // Names the GUI shows for a setting's list of values, in list order (the config file keeps the values)
  auto SetLabels = [&config](const std::string& key, const std::vector<std::string>& labels)
  {
    config[key].GetValue()->GetValueRange()->SetLabels(labels);
  };

  config.Set("GameXMLFile", s_gameXMLFilePath);
  config.Set("InitStateFile", "");
  // CModel3
  config.Set("PowerPCFrequency", 0u, "Core", 0u, 200u);
  config["PowerPCFrequency"].GetValue()->GetValueRange()->SetSliderFormat("%u MHz", "Auto"); // 0 = chosen by default game stepping
  config["PowerPCFrequency"].GetValue()->GetValueRange()->SetNote("Model 3 only");
  config.Set("MultiThreaded", true,"Core");
  config.Set("GPUMultiThreaded", true, "Core");
  config.Set("IdleSkip", true, "Core");
  // CModel1, CModel2: the video board's geometrizer simulated (high level,
  // fast), else its DSP programs run (low level, more accurate). Model 2:
  // only 2B has the low level one (2A/2C are always simulated)
  config.Set("HighLevelGeometrizer", true, "Core");
  config["HighLevelGeometrizer"].GetValue()->GetValueRange()->SetNote("Model 1/2 only");
  // CModel1, CModel2: how translucent polygons (Model 1 moire, Model 2
  // checkerboard) are drawn: every other pixel (1x1), every other pixel of
  // the native grid (scaled with the resolution), or blended 50%
  config.Set("Transparency", 0, "Video", 0, 0, { 0,1,2 });
  SetLabels("Transparency", { "Original", "Moire", "Blend" });
  config["Transparency"].GetValue()->GetValueRange()->SetNote("Model 1/2 only");
  config.Set<std::string>("ROMDirectory", FileSystemPath::GetPath(FileSystemPath::ROMs), "Core", "", ""); // where the GUI looks for <romset>.zip
  // 2D and 3D graphics engines
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
  config.Set("MultiTexture", false, "Legacy3D");
  config.Set<std::string>("VertexShader", "", "Legacy3D", "", "");
  config.Set<std::string>("FragmentShader", "", "Legacy3D", "", "");
#endif

  // CSoundBoard
  config.Set("EmulateSound", true, "Sound");
  config.Set("Balance", 0.0f, "Sound", -100.f, 100.f);
  config.Set("BalanceLeftRight", 0.0f, "Sound", -100.f, 100.f);
  config.Set("BalanceFrontRear", 0.0f, "Sound", -100.f, 100.f);
  config.Set("NbSoundChannels", 4, "Sound", 0, 0, { 1,2,4 });
  SetLabels("NbSoundChannels", { "Mono", "Stereo", "Quad (4 channels)" });
  // CDSB

  config.Set("EmulateDSB", true, "Sound");
  config.Set("SoundVolume", 100, "Sound", 0, 200);
  config.Set("MusicVolume", 100, "Sound", 0, 200);
  // CDriveBoard
#ifdef SUPERMODEL_PS5_VULKAN   // the drive boards' force feedback on the DualSense's motors (PS5Gyro::Rumble)
  config.Set("ForceFeedback", true, "ForceFeedback");
#else
  config.Set("ForceFeedback", false, "ForceFeedback");
#endif

  // Platform-specific/UI
  config.Set("New3DEngine", true, "Video");
  config["New3DEngine"].GetValue()->GetValueRange()->SetNote("Model 3 only");
  config.Set("QuadRendering", true, "Video");
  config.Set("UploadBuffer2D", true, "Video"); // upload the 2D layers through a pixel buffer
  config.Set("BatchedDraws", 1, "Video", 0, 2); // New3D: 0 = a draw per mesh, 1 = one glMultiDrawArrays per viewport, 2 = glMultiDrawArraysIndirect
  config.Set("XResolution", 496, "Video");
  config.Set("YResolution", 384, "Video");
  config.SetEmpty("WindowXPosition");
  config.SetEmpty("WindowYPosition");
  config.Set("FullScreen", false, "Video");
  config.Set("BorderlessWindow", false, "Video");
  config.Set("Supersampling", 1, "Video", 1, 8);
  config.Set("CRTcolors", int(0), "Video", 0, 0, { 0,1,2,3,4,5 });
  SetLabels("CRTcolors", { "None", "ARI/D93 (JP games)", "PVM_20M2U/D93", "BT601_525/D93", "BT601_525/D65 (US games)", "BT601_625/D65 (EUR/AUS games)" });
  config.Set("UpscaleMode", 2, "Video", 0, 0, { 0,1,2,3 });
  SetLabels("UpscaleMode", { "None (sharp pixels)", "Biquintic", "Bilinear", "Bicubic" });
  config.Set("WideScreen", false, "Video");
  config.Set("Stretch", false, "Video");
  config.Set("WideBackground", false, "Video");
  config.Set("VSync", true, "Video");
  config.Set("Throttle", true, "Video");
  config.Set("RefreshRate", 60.0f, "Video", 0.0f, 0.0f, { 57.524f, 60.f });
  SetLabels("RefreshRate", { "57.524 Hz (original hardware)", "60 Hz" });
  config.Set("ShowFrameRate", false, "Video");
  config.Set("NvramCountry", int(1), "Core", 0, 0, { 0,1,2,3,4,5 });   // PS5: the country set in Model 3 games' NVRAM (s_nvramCountries)
  config.Set("NvramStandalone", true, "Core");   // PS5: Model 3 games' NVRAM link mode set to stand-alone (no linked cabinets here)
  config.Set("NvramDrink", true, "Core");        // PS5: Virtua Fighter 2 and 3's DRINK set OK in NVRAM
  config.Set("NvramNude", true, "Core");         // PS5: Virtua Fighter 3's NUDE set OK in NVRAM
  config.Set("HideNotWorking", true, "Core");
  // Linked cabinets on a split screen (CLinkedModel1 to 3, CLinkedSystem32); 0 (Auto): one per controller
#ifdef SUPERMODEL_PS5_MENU
  config.Set("LinkedPlayers", int(0), "Core", 0, 0, { 0,1,2,3,4 });
#else
  config.Set("LinkedPlayers", int(1), "Core", 0, 0, { 0,1,2,3,4 });
#endif
  config.Set("TriggerEffects", int(1), "Core", 0, 0, { 0,1,2,3,4,5 });   // PS5: the adaptive triggers (PS5Gyro::Triggers)
  config.Set("InvertStickY", false, "Core");   // PS5: the flight games' stick up/down turned over (ApplyButtons)
  config.Set("PerfLog", false, "Core");   // PS5: timings every 2 s, presents, button presses in the console (for testing)
  config.Set("GameHelpTime", int(5), "Core", 0, 0, { 0,3,5,10,15 });   // PS5: seconds of the buttons' help as a game starts (0: off)   // PS5: the shelf leaves off the games that don't play yet (StationHost's NOT_WORKING)
  #ifdef SUPERMODEL_PS5
  config.Set("Crosshairs", int(1), "Video", 0, 0, { 0,1,2,3 });   // no light gun on a PS5: player 1's aim shown
#else
  config.Set("Crosshairs", int(0), "Video", 0, 0, { 0,1,2,3 });
#endif
  SetLabels("Crosshairs", { "None", "Player 1 only", "Player 2 only", "Players 1 & 2" });
  config.Set<std::string>("CrosshairStyle", "vector", "Video", "", "", { "bmp","vector" });
  SetLabels("CrosshairStyle", { "Bitmap", "Vector" });
  config.Set("NoWhiteFlash", false, "Video");
  config.Set("FlipStereo", false, "Sound");
#ifdef SUPERMODEL_WIN32
  config.Set<std::string>("InputSystem", "dinput", "Core", "", "", { "sdl","sdlgamepad","dinput","xinput","rawinput" });
  SetLabels("InputSystem", { "SDL (joystick)", "SDL (gamepad)", "DirectInput", "XInput", "Raw Input (multiple mice/keyboards)" });
  // DirectInput ForceFeedback
  config.Set("DirectInputConstForceLeftMax", 100, "ForceFeedback", 0, 100);
  config.Set("DirectInputConstForceRightMax", 100, "ForceFeedback", 0, 100);
  config.Set("DirectInputSelfCenterMax", 100, "ForceFeedback", 0, 100);
  config.Set("DirectInputFrictionMax", 100, "ForceFeedback", 0, 100);
  config.Set("DirectInputVibrateMax", 100, "ForceFeedback", 0, 100);
  // XInput ForceFeedback
  config.Set("XInputConstForceThreshold", 30, "ForceFeedback", 0, 100);
  config.Set("XInputConstForceMax", 100, "ForceFeedback", 0, 100);
  config.Set("XInputVibrateMax", 100, "ForceFeedback", 0, 100);
  config.Set("XInputStereoVibration", true, "ForceFeedback");
  // SDL ForceFeedback
  config.Set("SDLConstForceMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLSelfCenterMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLFrictionMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLVibrateMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLConstForceThreshold", 30, "ForceFeedback", 0, 100);
#else
  config.Set<std::string>("InputSystem", "sdl", "Core", "", "", { "sdl","sdlgamepad" });
  SetLabels("InputSystem", { "SDL (joystick)", "SDL (gamepad)" });
  // SDL ForceFeedback
  config.Set("SDLConstForceMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLSelfCenterMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLFrictionMax", 100, "ForceFeedback", 0, 100);
  config.Set("SDLVibrateMax", 100, "ForceFeedback", 0, 100);
#ifdef SUPERMODEL_PS5_VULKAN   // the DualSense: the wheel's lighter pulls felt too (a drive board test's roll is about 35%)
  config.Set("SDLConstForceThreshold", 10, "ForceFeedback", 0, 100);
#else
  config.Set("SDLConstForceThreshold", 30, "ForceFeedback", 0, 100);
#endif
#endif
  // Network. PortIn is the port of the network server (net board and PRO-1000
  // SCSI TCP bridge). PortOut and AddressOut give the next net board machine.
  config.Set("Network", false, "Network");
  config.Set("SimulateNet", true, "Network");
  config.Set("PortIn", unsigned(NetProtocol::DEFAULT_PORT), "Network");
  config.Set("PortOut", unsigned(1971), "Network");
  config.Set<std::string>("AddressOut", "127.0.0.1", "Network", "", "");

#ifdef SUPERMODEL_WIN32
  config.Set<std::string>("Outputs", "none", "Misc", "", "", { "none","win","net" });
  SetLabels("Outputs", { "None", "Windows messages", "Network (TCP/UDP)" });
#else
  config.Set<std::string>("Outputs", "none", "Misc", "", "", { "none","net" });
  SetLabels("Outputs", { "None", "Network (TCP/UDP)" });
#endif
  config.Set<bool>("OutputsWithLF", false, "Misc");
  config.Set<unsigned int>("OutputsTCPPort", 8000, "Misc", 1024, 65535);
  config.Set<unsigned int>("OutputsUDPBroadcastPort", 8001, "Misc", 1024, 65535);

  config.Set("DumpMemory", false, "Misc");
  config.Set("DumpTextures", false, "Misc");

  //
  // Input sensitivity
  //
  config.Set<unsigned>("InputDigitalSensitivity", DEFAULT_DIGITAL_SENSITIVITY, "Sensitivity", 0, 100);
  config.Set<unsigned>("InputDigitalDecaySpeed", DEFAULT_DIGITAL_DECAYSPEED, "Sensitivity", 0, 100);
  config.Set<unsigned>("InputKeySensitivity", DEFAULT_DIGITAL_SENSITIVITY, "Sensitivity", 0, 100);
  config.Set<unsigned>("InputKeyDecaySpeed", DEFAULT_DIGITAL_DECAYSPEED, "Sensitivity", 0, 100);

  config.Set<unsigned>("InputMouseXDeadZone", DEFAULT_MSE_DEADZONE, "Sensitivity", 0, 99);
  config.Set<unsigned>("InputMouseYDeadZone", DEFAULT_MSE_DEADZONE, "Sensitivity", 0, 99);
  config.Set<unsigned>("InputMouseZDeadZone", DEFAULT_MSE_DEADZONE, "Sensitivity", 0, 99);

  // Joystick axes, for all joysticks (InputJoy<n>... settings for an individual joystick override these)
  static const char* joyAxisIds[] = { "X", "Y", "Z", "RX", "RY", "RZ", "S1", "S2" };
  for (const char* axis : joyAxisIds)
    config.Set<unsigned>(std::string("InputJoy") + axis + "DeadZone", DEFAULT_JOY_DEADZONE, "Sensitivity", 0, 99);
  for (const char* axis : joyAxisIds)
    config.Set<unsigned>(std::string("InputJoy") + axis + "Saturation", DEFAULT_JOY_SATURATION, "Sensitivity", 1, 200);

  //
  // controls
  //

  // Common
  config.Set<std::string>("InputStart1", "KEY_1,JOY1_BUTTON9", "Input", "", "");
  config.Set<std::string>("InputStart2", "KEY_2,JOY2_BUTTON9", "Input", "", "");
  config.Set<std::string>("InputCoin1", "KEY_3,JOY1_BUTTON10", "Input", "", "");
  config.Set<std::string>("InputCoin2", "KEY_4,JOY2_BUTTON10", "Input", "", "");
  config.Set<std::string>("InputServiceA", "KEY_5", "Input", "", "");
  config.Set<std::string>("InputServiceB", "KEY_7", "Input", "", "");
  config.Set<std::string>("InputTestA", "KEY_6", "Input", "", "");
  config.Set<std::string>("InputTestB", "KEY_8", "Input", "", "");

  // 4-way digital joysticks
  config.Set<std::string>("InputJoyUp", "KEY_UP,JOY1_UP", "Input", "", "");
  config.Set<std::string>("InputJoyDown", "KEY_DOWN,JOY1_DOWN", "Input", "", "");
  config.Set<std::string>("InputJoyLeft", "KEY_LEFT,JOY1_LEFT", "Input", "", "");
  config.Set<std::string>("InputJoyRight", "KEY_RIGHT,JOY1_RIGHT", "Input", "", "");
  config.Set<std::string>("InputJoyUp2", "JOY2_UP", "Input", "", "");
  config.Set<std::string>("InputJoyDown2", "JOY2_DOWN", "Input", "", "");
  config.Set<std::string>("InputJoyLeft2", "JOY2_LEFT", "Input", "", "");
  config.Set<std::string>("InputJoyRight2", "JOY2_RIGHT", "Input", "", "");

  // Fighting game buttons
  config.Set<std::string>("InputPunch", "KEY_A,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputKick", "KEY_S,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputGuard", "KEY_D,JOY1_BUTTON3", "Input", "", "");
  config.Set<std::string>("InputEscape", "KEY_F,JOY1_BUTTON4", "Input", "", "");
  config.Set<std::string>("InputPunch2", "JOY2_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputKick2", "JOY2_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputGuard2", "JOY2_BUTTON3", "Input", "", "");
  config.Set<std::string>("InputEscape2", "JOY2_BUTTON4", "Input", "", "");
  config.Set<std::string>("InputButton5", "KEY_G,JOY1_BUTTON6", "Input", "", "");
  config.Set<std::string>("InputButton6", "KEY_H,JOY1_RZAXIS_POS", "Input", "", "");
  config.Set<std::string>("InputButton52", "JOY2_BUTTON6", "Input", "", "");
  config.Set<std::string>("InputButton62", "JOY2_RZAXIS_POS", "Input", "", "");

  // Spikeout buttons
  config.Set<std::string>("InputShift", "KEY_A,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputBeat", "KEY_S,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputCharge", "KEY_D,JOY1_BUTTON3", "Input", "", "");
  config.Set<std::string>("InputJump", "KEY_F,JOY1_BUTTON4", "Input", "", "");

  // Virtua Striker buttons
  config.Set<std::string>("InputShortPass", "KEY_A,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputLongPass", "KEY_S,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputShoot", "KEY_D,JOY1_BUTTON3", "Input", "", "");
  config.Set<std::string>("InputShortPass2", "JOY2_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputLongPass2", "JOY2_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputShoot2", "JOY2_BUTTON3", "Input", "", "");

  // Steering wheel
  config.Set<std::string>("InputSteeringLeft", "KEY_LEFT", "Input", "", "");
  config.Set<std::string>("InputSteeringRight", "KEY_RIGHT", "Input", "", "");
  config.Set<std::string>("InputSteering", "JOY1_XAXIS", "Input", "", "");

  // Pedals
  config.Set<std::string>("InputAccelerator", "KEY_UP,JOY1_UP", "Input", "", "");
  config.Set<std::string>("InputBrake", "KEY_DOWN,JOY1_DOWN", "Input", "", "");

  // Up/down shifter manual transmission (all racers)
  config.Set<std::string>("InputGearShiftUp", "KEY_Y", "Input", "", "");
  config.Set<std::string>("InputGearShiftDown", "KEY_H", "Input", "", "");

  // 4-Speed manual transmission (Daytona 2, Sega Rally 2, Scud Race)
#ifdef SUPERMODEL_PS5   // the DualSense: R1/L1 shift up and down through the gears (they were 2 and 1 as well)
  config.Set<std::string>("InputGearShift1", "KEY_Q", "Input", "", "");
  config.Set<std::string>("InputGearShift2", "KEY_W", "Input", "", "");
  config.Set<std::string>("InputGearShift3", "KEY_E", "Input", "", "");
  config.Set<std::string>("InputGearShift4", "KEY_R", "Input", "", "");
#else
  config.Set<std::string>("InputGearShift1", "KEY_Q,JOY1_BUTTON5", "Input", "", "");
  config.Set<std::string>("InputGearShift2", "KEY_W,JOY1_BUTTON6", "Input", "", "");
  config.Set<std::string>("InputGearShift3", "KEY_E,JOY1_BUTTON7", "Input", "", "");
  config.Set<std::string>("InputGearShift4", "KEY_R,JOY1_BUTTON8", "Input", "", "");
#endif
  config.Set<std::string>("InputGearShiftN", "KEY_T", "Input", "", "");

  // VR4 view change buttons (Daytona 2, Le Mans 24, Scud Race)
  config.Set<std::string>("InputVR1", "KEY_A,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputVR2", "KEY_S,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputVR3", "KEY_D,JOY1_BUTTON3", "Input", "", "");
  config.Set<std::string>("InputVR4", "KEY_F,JOY1_BUTTON4", "Input", "", "");

  // Single view change button (Dirt Devils, ECA, Harley-Davidson, Sega Rally 2)
  config.Set<std::string>("InputViewChange", "KEY_A,JOY1_BUTTON1", "Input", "", "");

  // Handbrake (Sega Rally 2)
  config.Set<std::string>("InputHandBrake", "KEY_S,JOY1_BUTTON2", "Input", "", "");

  // Harley-Davidson controls
  config.Set<std::string>("InputRearBrake", "KEY_S,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputMusicSelect", "KEY_D,JOY1_BUTTON3", "Input", "", "");

  // Virtual On macros
  config.Set<std::string>("InputTwinJoyTurnLeft", "KEY_Q,JOY1_RXAXIS_NEG", "Input", "", "");
  config.Set<std::string>("InputTwinJoyTurnRight", "KEY_W,JOY1_RXAXIS_POS", "Input", "", "");
  config.Set<std::string>("InputTwinJoyForward", "KEY_UP,JOY1_YAXIS_NEG", "Input", "", "");
  config.Set<std::string>("InputTwinJoyReverse", "KEY_DOWN,JOY1_YAXIS_POS", "Input", "", "");
  config.Set<std::string>("InputTwinJoyStrafeLeft", "KEY_LEFT,JOY1_XAXIS_NEG", "Input", "", "");
  config.Set<std::string>("InputTwinJoyStrafeRight", "KEY_RIGHT,JOY1_XAXIS_POS", "Input", "", "");
  config.Set<std::string>("InputTwinJoyJump", "KEY_E,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputTwinJoyCrouch", "KEY_R,JOY1_BUTTON2", "Input", "", "");

  // Virtual On individual joystick mapping
  config.Set<std::string>("InputTwinJoyLeft1", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyLeft2", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyRight1", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyRight2", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyUp1", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyUp2", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyDown1", "NONE", "Input", "", "");
  config.Set<std::string>("InputTwinJoyDown2", "NONE", "Input", "", "");

  // Virtual On buttons
  config.Set<std::string>("InputTwinJoyShot1", "KEY_A,JOY1_BUTTON5", "Input", "", "");
  config.Set<std::string>("InputTwinJoyShot2", "KEY_S,JOY1_BUTTON6", "Input", "", "");
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputTwinJoyTurbo1", "KEY_Z,JOY1_ZAXIS_POS", "Input", "", "");
#else
  config.Set<std::string>("InputTwinJoyTurbo1", "KEY_Z,JOY1_BUTTON7", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputTwinJoyTurbo2", "KEY_X,JOY1_RZAXIS_POS", "Input", "", "");
#else
  config.Set<std::string>("InputTwinJoyTurbo2", "KEY_X,JOY1_BUTTON8", "Input", "", "");
#endif

  // Analog joystick (Star Wars Trilogy)
  config.Set<std::string>("InputAnalogJoyLeft", "KEY_LEFT", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyRight", "KEY_RIGHT", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyUp", "KEY_UP", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyDown", "KEY_DOWN", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyX", "JOY_XAXIS,MOUSE_XAXIS", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyY", "JOY_YAXIS,MOUSE_YAXIS", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyTrigger", "KEY_A,JOY_BUTTON1,MOUSE_LEFT_BUTTON", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyEvent", "KEY_S,JOY_BUTTON2,MOUSE_RIGHT_BUTTON", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyTrigger2", "KEY_D,JOY_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputAnalogJoyEvent2", "NONE", "Input", "", "");

  // Light guns (Lost World)
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputGunLeft", "KEY_LEFT,JOY1_POV1_LEFT", "Input", "", "");
#else
  config.Set<std::string>("InputGunLeft", "KEY_LEFT", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputGunRight", "KEY_RIGHT,JOY1_POV1_RIGHT", "Input", "", "");
#else
  config.Set<std::string>("InputGunRight", "KEY_RIGHT", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputGunUp", "KEY_UP,JOY1_POV1_UP", "Input", "", "");
#else
  config.Set<std::string>("InputGunUp", "KEY_UP", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputGunDown", "KEY_DOWN,JOY1_POV1_DOWN", "Input", "", "");
#else
  config.Set<std::string>("InputGunDown", "KEY_DOWN", "Input", "", "");
#endif
#ifdef SUPERMODEL_PS5   // no mouse: its axis (always "set", at 0) would hide the stick's
  config.Set<std::string>("InputGunX", "JOY1_XAXIS", "Input", "", "");
#else
  config.Set<std::string>("InputGunX", "MOUSE_XAXIS,JOY1_XAXIS", "Input", "", "");
#endif
#ifdef SUPERMODEL_PS5   // no mouse: its axis (always "set", at 0) would hide the stick's
  config.Set<std::string>("InputGunY", "JOY1_YAXIS", "Input", "", "");
#else
  config.Set<std::string>("InputGunY", "MOUSE_YAXIS,JOY1_YAXIS", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputTrigger", "KEY_A,JOY1_RZAXIS_POS,JOY1_BUTTON1,MOUSE_LEFT_BUTTON", "Input", "", "");
#else
  config.Set<std::string>("InputTrigger", "KEY_A,JOY1_BUTTON1,MOUSE_LEFT_BUTTON", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputOffscreen", "KEY_S,JOY1_ZAXIS_POS,JOY1_BUTTON2,MOUSE_RIGHT_BUTTON", "Input", "", "");
#else
  config.Set<std::string>("InputOffscreen", "KEY_S,JOY1_BUTTON2,MOUSE_RIGHT_BUTTON", "Input", "", "");
#endif
  config.Set<std::string>("InputAutoTrigger", "0", "Input", "", "");
#ifdef SUPERMODEL_PS5   // player 2's gun on the second DualSense, as player 1's: R2 or Cross fires, L2 or Circle reloads, the D-pad nudges the aim
  config.Set<std::string>("InputGunLeft2", "JOY2_POV1_LEFT", "Input", "", "");
  config.Set<std::string>("InputGunRight2", "JOY2_POV1_RIGHT", "Input", "", "");
  config.Set<std::string>("InputGunUp2", "JOY2_POV1_UP", "Input", "", "");
  config.Set<std::string>("InputGunDown2", "JOY2_POV1_DOWN", "Input", "", "");
  config.Set<std::string>("InputGunX2", "JOY2_XAXIS", "Input", "", "");
  config.Set<std::string>("InputGunY2", "JOY2_YAXIS", "Input", "", "");
  config.Set<std::string>("InputTrigger2", "JOY2_RZAXIS_POS,JOY2_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputOffscreen2", "JOY2_ZAXIS_POS,JOY2_BUTTON2", "Input", "", "");
#else
  config.Set<std::string>("InputGunLeft2", "NONE", "Input", "", "");
  config.Set<std::string>("InputGunRight2", "NONE", "Input", "", "");
  config.Set<std::string>("InputGunUp2", "NONE", "Input", "", "");
  config.Set<std::string>("InputGunDown2", "NONE", "Input", "", "");
  config.Set<std::string>("InputGunX2", "JOY2_XAXIS", "Input", "", "");
  config.Set<std::string>("InputGunY2", "JOY2_YAXIS", "Input", "", "");
  config.Set<std::string>("InputTrigger2", "JOY2_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputOffscreen2", "JOY2_BUTTON2", "Input", "", "");
#endif
  config.Set<std::string>("InputAutoTrigger2", "0", "Input", "", "");

  // Analog guns (Ocean Hunter, LA Machineguns)
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputAnalogGunLeft", "KEY_LEFT,JOY1_POV1_LEFT", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunLeft", "KEY_LEFT", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputAnalogGunRight", "KEY_RIGHT,JOY1_POV1_RIGHT", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunRight", "KEY_RIGHT", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputAnalogGunUp", "KEY_UP,JOY1_POV1_UP", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunUp", "KEY_UP", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputAnalogGunDown", "KEY_DOWN,JOY1_POV1_DOWN", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunDown", "KEY_DOWN", "Input", "", "");
#endif
#ifdef SUPERMODEL_PS5   // no mouse: its axis (always "set", at 0) would hide the stick's
  config.Set<std::string>("InputAnalogGunX", "JOY1_XAXIS", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunX", "MOUSE_XAXIS,JOY1_XAXIS", "Input", "", "");
#endif
#ifdef SUPERMODEL_PS5   // no mouse: its axis (always "set", at 0) would hide the stick's
  config.Set<std::string>("InputAnalogGunY", "JOY1_YAXIS", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunY", "MOUSE_YAXIS,JOY1_YAXIS", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputAnalogTriggerLeft", "KEY_A,JOY1_RZAXIS_POS,JOY1_BUTTON1,MOUSE_LEFT_BUTTON", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogTriggerLeft", "KEY_A,JOY1_BUTTON1,MOUSE_LEFT_BUTTON", "Input", "", "");
#endif
  #ifdef SUPERMODEL_PS5   // the DualSense: R2 fires, L2 reloads, the D-pad nudges the aim; L2/R2 are Virtual-On's turbo
  config.Set<std::string>("InputAnalogTriggerRight", "KEY_S,JOY1_ZAXIS_POS,JOY1_BUTTON2,MOUSE_RIGHT_BUTTON", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogTriggerRight", "KEY_S,JOY1_BUTTON2,MOUSE_RIGHT_BUTTON", "Input", "", "");
#endif
#ifdef SUPERMODEL_PS5   // player 2's gun on the second DualSense, as player 1's (it had no trigger: player 2 couldn't fire)
  config.Set<std::string>("InputAnalogGunLeft2", "JOY2_POV1_LEFT", "Input", "", "");
  config.Set<std::string>("InputAnalogGunRight2", "JOY2_POV1_RIGHT", "Input", "", "");
  config.Set<std::string>("InputAnalogGunUp2", "JOY2_POV1_UP", "Input", "", "");
  config.Set<std::string>("InputAnalogGunDown2", "JOY2_POV1_DOWN", "Input", "", "");
  config.Set<std::string>("InputAnalogGunX2", "JOY2_XAXIS", "Input", "", "");
  config.Set<std::string>("InputAnalogGunY2", "JOY2_YAXIS", "Input", "", "");
  config.Set<std::string>("InputAnalogTriggerLeft2", "JOY2_RZAXIS_POS,JOY2_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputAnalogTriggerRight2", "JOY2_ZAXIS_POS,JOY2_BUTTON2", "Input", "", "");
#else
  config.Set<std::string>("InputAnalogGunLeft2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogGunRight2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogGunUp2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogGunDown2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogGunX2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogGunY2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogTriggerLeft2", "NONE", "Input", "", "");
  config.Set<std::string>("InputAnalogTriggerRight2", "NONE", "Input", "", "");
#endif

  // Ski Champ controls
  config.Set<std::string>("InputSkiLeft", "KEY_LEFT", "Input", "", "");
  config.Set<std::string>("InputSkiRight", "KEY_RIGHT", "Input", "", "");
  config.Set<std::string>("InputSkiUp", "KEY_UP", "Input", "", "");
  config.Set<std::string>("InputSkiDown", "KEY_DOWN", "Input", "", "");
  config.Set<std::string>("InputSkiX", "JOY1_XAXIS", "Input", "", "");
  config.Set<std::string>("InputSkiY", "JOY1_YAXIS", "Input", "", "");
  config.Set<std::string>("InputSkiPollLeft", "KEY_A,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputSkiPollRight", "KEY_S,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputSkiSelect1", "KEY_Q,JOY1_BUTTON3", "Input", "", "");
  config.Set<std::string>("InputSkiSelect2", "KEY_W,JOY1_BUTTON4", "Input", "", "");
  config.Set<std::string>("InputSkiSelect3", "KEY_E,JOY1_BUTTON5", "Input", "", "");

  // Magical Truck Adventure controls
  config.Set<std::string>("InputMagicalLeverUp1", "KEY_UP", "Input", "", "");
  config.Set<std::string>("InputMagicalLeverDown1", "KEY_DOWN", "Input", "", "");
  config.Set<std::string>("InputMagicalLeverUp2", "NONE", "Input", "", "");
  config.Set<std::string>("InputMagicalLeverDown2", "NONE", "Input", "", "");
  config.Set<std::string>("InputMagicalLever1", "JOY1_YAXIS", "Input", "", "");
  config.Set<std::string>("InputMagicalLever2", "JOY2_YAXIS", "Input", "", "");
  config.Set<std::string>("InputMagicalPedal1", "KEY_A,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputMagicalPedal2", "KEY_S,JOY2_BUTTON1", "Input", "", "");

  // Sega Bass Fishing / Get Bass controls
  config.Set<std::string>("InputFishingRodLeft", "KEY_LEFT", "Input", "", "");
  config.Set<std::string>("InputFishingRodRight", "KEY_RIGHT", "Input", "", "");
  config.Set<std::string>("InputFishingRodUp", "KEY_UP", "Input", "", "");
  config.Set<std::string>("InputFishingRodDown", "KEY_DOWN", "Input", "", "");
  config.Set<std::string>("InputFishingStickLeft", "KEY_A", "Input", "", "");
  config.Set<std::string>("InputFishingStickRight", "KEY_D", "Input", "", "");
  config.Set<std::string>("InputFishingStickUp", "KEY_W", "Input", "", "");
  config.Set<std::string>("InputFishingStickDown", "KEY_S", "Input", "", "");
  config.Set<std::string>("InputFishingRodX", "JOY1_XAXIS", "Input", "", "");
  config.Set<std::string>("InputFishingRodY", "JOY1_YAXIS", "Input", "", "");
  config.Set<std::string>("InputFishingStickX", "JOY1_RXAXIS", "Input", "", "");
  config.Set<std::string>("InputFishingStickY", "JOY1_RYAXIS", "Input", "", "");
  config.Set<std::string>("InputFishingReel", "KEY_SPACE,JOY1_ZAXIS_POS", "Input", "", "");
  config.Set<std::string>("InputFishingCast", "KEY_Z,JOY1_BUTTON1", "Input", "", "");
  config.Set<std::string>("InputFishingSelect", "KEY_X,JOY1_BUTTON2", "Input", "", "");
  config.Set<std::string>("InputFishingTension", "KEY_T,JOY1_ZAXIS_NEG", "Input", "", "");



  return config;
}

static void Title(void)
{
  printf("Supermodel: A Sega Model Series Arcade Emulator (Version %s)\n", SupermodelVersion().c_str());
  puts("Copyright 2003-2026 by The Supermodel Team");
}

static void Help(void)
{
  Util::Config::Node defaultConfig = DefaultConfig();
  puts("Usage: Supermodel <romset> [options]");
  puts("ROM set must be a valid ZIP file containing a single game.");
  puts("");
  puts("General Options:");
  puts("  -?, -h, -help, --help   Print this help text");
  puts("  -version, --version     Print the version and quit");
  puts("  -print-games            List supported games and quit");
  puts("  -output-dat=<file>      Write a DAT file for ROM auditing tools and quit");
  printf("  -game-xml-file=<file>   ROM set definition file [Default: %s]\n", s_gameXMLFilePath.c_str());
  printf("  -log-output=<outputs>   Log output destination(s) [Default: %s]\n", s_logFilePath.c_str());
  puts("  -log-level=<level>      Logging threshold [Default: info]");
  puts("");
  puts("Core Options:");
  puts("  -ppc-frequency=<mhz>    PowerPC frequency (default varies by stepping)");
  puts("  -no-threads             Disable multi-threading entirely");
  puts("  -gpu-multi-threaded     Run graphics rendering in separate thread [Default]");
  puts("  -no-gpu-thread          Run graphics rendering in main thread");
  puts("  -idle-skip              Skip PowerPC idle loops [Default]");
  puts("  -no-idle-skip           Execute PowerPC idle loops in full");
  puts("  -high-level-geometrizer  Model 1/2 only: simulate the geometrizer (fast)");
  puts("                          [Default]");
  puts("  -no-high-level-geometrizer  Model 1/2 only: run the geometrizer DSP programs");
  puts("                          (more accurate, slower; Model 2: 2B games only)");
  puts("  -load-state=<file>      Load save state after starting");
  puts("");
  puts("Video Options:");
  puts("  -res=<x>,<y>            Resolution [Default: 496,384]");
  puts("  -ss=<n>                 Supersampling (range 1-8)");
  puts("  -window-pos=<x>,<y>     Window position [Default: centered]");
  puts("  -window                 Windowed mode [Default]");
  puts("  -borderless             Windowed mode with no border");
  puts("  -fullscreen             Full screen mode");
  puts("  -wide-screen            Expand 3D field of view to screen width");
  puts("  -wide-bg                When wide-screen mode is enabled, also expand the 2D");
  puts("                          background layer to screen width");
  puts("  -stretch                Fit viewport to resolution, ignoring aspect ratio");
  puts("  -linked-players=<n>     Linked cabinets on a split screen, 2 to 4, or 0 for");
  puts("                          one per connected controller (sets daytona,");
  puts("                          srallyc, manxtt, motoraid, indy500, stcc, overrev,");
  puts("                          sgt24h, von, daytona2, scud, srally2, lemans24,");
  puts("                          dirtdvls, harley, skichamp, spikeout, spikeofe, von2,");
  puts("                          vr, vformula, wingwar, f1lap, radr, orunners,");
  puts("                          scross, and most of their other versions)");
  puts("                          [Default: 1, off]");
  puts("  -upscalemode=<n>        2D layer upscaling filter mode (range 0-3)");
  puts("  -crtcolors=<n>          CRT color emulation (range 0-5)");
  puts("  -transparency=<n>       Model 1/2 translucent polygons: 0=original (1x1 pixel");
  puts("                          checkerboard) [Default], 1=moire (native pixel");
  puts("                          checkerboard, scaled), 2=blend");
  puts("  -no-throttle            Disable frame rate lock");
  puts("  -vsync                  Lock to vertical refresh rate [Default]");
  puts("  -no-vsync               Do not lock to vertical refresh rate");
  puts("  -true-hz                Use true Model 3 refresh rate of 57.524 Hz");
  puts("  -show-fps               Display frame rate in window title bar");
  puts("  -crosshairs=<n>         Crosshairs configuration for gun games:");
  puts("                          0=none [Default], 1=P1 only, 2=P2 only, 3=P1 & P2");
  puts("  -crosshair-style=<s>    Crosshair style: vector or bmp. [Default: vector]");
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
  puts("  -new3d                  New 3D engine by Ian Curtis [Default]");
#endif
  puts("  -quad-rendering         Enable proper quad rendering [Default]");
  puts("  -no-quad-rendering      Render quads as triangles");
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
  puts("  -legacy3d               Legacy 3D engine (faster but less accurate)");
  puts("  -multi-texture          Use 8 texture maps for decoding (legacy engine)");
  puts("  -no-multi-texture       Decode to single texture (legacy engine) [Default]");
#endif
  puts("  -no-white-flash         Disables white flash when games disable 3D rendering");
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
  puts("  -vert-shader=<file>     Load Real3D vertex shader for 3D rendering (legacy");
  puts("                          engine)");
  puts("  -frag-shader=<file>     Load Real3D fragment shader for 3D rendering (legacy");
  puts("                          engine)");
#endif
  puts("  -print-gl-info          Print OpenGL driver information and quit");
  puts("");
  puts("Audio Options:");
  puts("  -sound-volume=<vol>     Volume of SCSP-generated sound in %, applies only");
  puts("                          when Digital Sound Board is present [Default: 100]");
  puts("  -music-volume=<vol>     Digital Sound Board volume in % [Default: 100]");
  puts("  -balance=<bal>          Relative front/rear balance in % [Default: 0]");
  puts("  -channels=<c>           Number of sound channels to use on host [Default: 4]");
  puts("  -flip-stereo            Swap left and right audio channels");
  puts("  -no-sound               Disable sound board emulation (sound effects)");
  puts("  -no-dsb                 Disable Digital Sound Board (MPEG music)");
  puts("");
  puts("Net Options:");
  puts("  -no-net                 Disable net board [Default]");
  puts("  -net                    Enable net board");
  puts("  -simulate-netboard      Simulate the net board [Default]");
  puts("  -emulate-netboard       Emulate the net board (requires -no-threads)");
  printf("  -port=<n>, -port-in=<n> TCP port of this machine (net board and PRO-1000)\n"
         "                          [Default: %u]\n", defaultConfig["PortIn"].ValueAs<unsigned>());
  printf("  -port-out=<n>           TCP port of the next machine [Default: %u]\n", defaultConfig["PortOut"].ValueAs<unsigned>());
  printf("  -address-out=<addr>     Address of the next machine [Default: %s]\n", defaultConfig["AddressOut"].ValueAs<std::string>().c_str());
  puts("");
  puts("Input Options:");
  puts("  -force-feedback         Enable force feedback (DirectInput, XInput)");
  puts("  -config-inputs          Configure keyboards, mice, and game controllers");
#ifdef SUPERMODEL_WIN32
  printf("  -input-system=<s>       Input system [Default: %s]\n", defaultConfig["InputSystem"].ValueAs<std::string>().c_str());
#endif
  puts("  -print-inputs           Prints current input configuration");
  puts("");
  puts("Output Options:");
  printf("  -outputs=<s>            Outputs [Default: %s]\n", defaultConfig["Outputs"].ValueAs<std::string>().c_str());
  puts("");
  puts("Debug Options:");
  puts("  -dump-memory            Write memory regions to files on exit");
  puts("  -dump-textures          Write textures to bitmap image files on exit");
#ifdef SUPERMODEL_DEBUGGER
  puts("  -disable-debugger       Completely disable debugger functionality");
  puts("  -enter-debugger         Enter debugger at start of emulation");
#endif // SUPERMODEL_DEBUGGER
#ifdef DEBUG
  puts("  -gfx-state=<file>       Produce graphics analysis for save state (works only");
  puts("                          with the legacy 3D engine and requires a");
  puts("                          GraphicsAnalysis directory to exist)");
#endif
  puts("");
}

struct ParsedCommandLine
{
  Util::Config::Node config = Util::Config::Node("CommandLine");
  std::vector<std::string> rom_files;
  bool error = false;
  bool print_help = false;
  bool print_games = false;
  std::string output_dat;
  bool print_gl_info = false;
  bool config_inputs = false;
  bool print_inputs = false;
  bool disable_debugger = false;
  bool enter_debugger = false;
#ifdef DEBUG
  std::string gfx_state;
#endif

  ParsedCommandLine()
  {
    // Logging is special: it is only parsed from the command line and
    // therefore, defaults are needed early
    config.Set("LogOutput", s_logFilePath.c_str());
    config.Set("LogLevel", "info");
  }
};

static ParsedCommandLine ParseCommandLine(int argc, char **argv)
{
  ParsedCommandLine cmd_line;
  static const std::map<std::string, std::string> valued_options
  { // -option=value
    { "-game-xml-file",         "GameXMLFile"             },
    { "-load-state",            "InitStateFile"           },
    { "-ppc-frequency",         "PowerPCFrequency"        },
    { "-crosshairs",            "Crosshairs"              },
    { "-crosshair-style",       "CrosshairStyle"          },
    { "-vert-shader",           "VertexShader"            },
    { "-frag-shader",           "FragmentShader"          },
    { "-sound-volume",          "SoundVolume"             },
    { "-music-volume",          "MusicVolume"             },
    { "-balance",               "Balance"                 },
    { "-channels", 	            "NbSoundChannels"         },
    { "-input-system",          "InputSystem"             },
    { "-outputs",               "Outputs"                 },
    { "-port",                  "PortIn"                  },
    { "-port-in",               "PortIn"                  },
    { "-port-out",              "PortOut"                 },
    { "-address-out",           "AddressOut"              },
    { "-linked-players",        "LinkedPlayers"           },
    { "-log-output",            "LogOutput"               },
    { "-log-level",             "LogLevel"                }
  };
  static const std::map<std::string, std::pair<std::string, bool>> bool_options
  { // -option
    { "-threads",             { "MultiThreaded",    true } },
    { "-no-threads",          { "MultiThreaded",    false } },
    { "-gpu-multi-threaded",  { "GPUMultiThreaded", true } },
    { "-no-gpu-thread",       { "GPUMultiThreaded", false } },
    { "-idle-skip",           { "IdleSkip",         true } },
    { "-no-idle-skip",        { "IdleSkip",         false } },
    { "-high-level-geometrizer",    { "HighLevelGeometrizer", true } },
    { "-no-high-level-geometrizer", { "HighLevelGeometrizer", false } },
    { "-window",              { "FullScreen",       false } },
    { "-fullscreen",          { "FullScreen",       true } },
    { "-borderless",          { "BorderlessWindow", true } },
    { "-no-wide-screen",      { "WideScreen",       false } },
    { "-wide-screen",         { "WideScreen",       true } },
    { "-stretch",             { "Stretch",          true } },
    { "-no-stretch",          { "Stretch",          false } },
    { "-wide-bg",             { "WideBackground",   true } },
    { "-no-wide-bg",          { "WideBackground",   false } },
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
    { "-no-multi-texture",    { "MultiTexture",     false } },
    { "-multi-texture",       { "MultiTexture",     true } },
#endif
    { "-throttle",            { "Throttle",         true } },
    { "-no-throttle",         { "Throttle",         false } },
    { "-vsync",               { "VSync",            true } },
    { "-no-vsync",            { "VSync",            false } },
    { "-show-fps",            { "ShowFrameRate",    true } },
    { "-no-fps",              { "ShowFrameRate",    false } },
    { "-new3d",               { "New3DEngine",      true } },
    { "-quad-rendering",      { "QuadRendering",    true } },
    { "-no-quad-rendering",   { "QuadRendering",    false } },
#if !defined(SUPERMODEL_OSX) && !defined(SUPERMODEL_NO_LEGACY3D)
    { "-legacy3d",            { "New3DEngine",      false } },
#endif
    { "-no-flip-stereo",      { "FlipStereo",       false } },
    { "-flip-stereo",         { "FlipStereo",       true } },
    { "-sound",               { "EmulateSound",     true } },
    { "-no-sound",            { "EmulateSound",     false } },
    { "-dsb",                 { "EmulateDSB",       true } },
    { "-no-dsb",              { "EmulateDSB",       false } },
    { "-no-white-flash",      { "NoWhiteFlash",     true } },
    { "-white-flash",         { "NoWhiteFlash",     false } },
    { "-net",                 { "Network",          true } },
    { "-no-net",              { "Network",          false } },
    { "-simulate-netboard",   { "SimulateNet",      true } },
    { "-emulate-netboard",    { "SimulateNet",      false } },
    { "-no-force-feedback",   { "ForceFeedback",    false } },
    { "-force-feedback",      { "ForceFeedback",    true } },
    { "-dump-memory",         { "DumpMemory",       true } },
    { "-dump-textures",       { "DumpTextures",     true } },
  };
  for (int i = 1; i < argc; i++)
  {
    std::string arg(argv[i]);
    if (arg[0] == '-')
    {
      // First, check maps
      size_t idx_equals = arg.find_first_of('=');
      if (idx_equals != std::string::npos)
      {
        std::string option(arg.begin(), arg.begin() + idx_equals);
        std::string value(arg.begin() + idx_equals + 1, arg.end());
        if (value.empty())
        {
          ErrorLog("Argument to '%s' cannot be blank.", option.c_str());
          cmd_line.error = true;
          continue;
        }
        auto it = valued_options.find(option);
        if (it != valued_options.end())
        {
          const std::string &config_key = it->second;
          cmd_line.config.Set(config_key, value);
          continue;
        }
      }
      else
      {
        auto it = bool_options.find(arg);
        if (it != bool_options.end())
        {
          const std::string &config_key = it->second.first;
          bool value = it->second.second;
          cmd_line.config.Set(config_key, value);
          continue;
        }
        else if (valued_options.find(arg) != valued_options.end())
        {
          ErrorLog("'%s' requires an argument.", argv[i]);
          cmd_line.error = true;
          continue;
        }
      }
      // Fell through -- handle special cases
      if (arg == "-?" || arg == "-h" || arg == "-help" || arg == "--help")
        cmd_line.print_help = true;
      else if (arg == "-print-games")
        cmd_line.print_games = true;
      else if (arg.find("-output-dat=") == 0)
        cmd_line.output_dat = arg.substr(arg.find('=') + 1);
      else if (arg == "-output-dat")
      {
        ErrorLog("'-output-dat' requires a file name.");
        cmd_line.error = true;
      }
      else if (arg == "-res" || arg.find("-res=") == 0)
      {
        std::vector<std::string> parts = Util::Format(arg).Split('=');
        if (parts.size() != 2)
        {ErrorLog("'-res' requires both a width and height (e.g., '-res=496,384').");
          cmd_line.error = true;
        }
        else
        {
          unsigned  x, y;
          if (2 == sscanf(&argv[i][4],"=%u,%u", &x, &y))
          {
            std::string xres = Util::Format() << x;
            std::string yres = Util::Format() << y;
            cmd_line.config.Set("XResolution", xres);
            cmd_line.config.Set("YResolution", yres);
          }
          else
          {
            ErrorLog("'-res' requires both a width and height (e.g., '-res=496,384').");
            cmd_line.error = true;
          }
        }
      }
      else if (arg == "-window-pos" || arg.find("-window-pos=") == 0)
      {
          std::vector<std::string> parts = Util::Format(arg).Split('=');
          if (parts.size() != 2)
          {
              ErrorLog("'-window-pos' requires both an X and Y position (e.g., '-window-pos=10,0').");
              cmd_line.error = true;
          }
          else
          {
              int xpos, ypos;
              if (2 == sscanf(&argv[i][11], "=%d,%d", &xpos, &ypos))
              {
                  cmd_line.config.Set("WindowXPosition", xpos);
                  cmd_line.config.Set("WindowYPosition", ypos);
              }
              else
              {
                  ErrorLog("'-window-pos' requires both an X and Y position (e.g., '-window-pos=10,0').");
                  cmd_line.error = true;
              }
          }
      }
      else if (arg == "-ss" || arg.find("-ss=") == 0) {

          std::vector<std::string> parts = Util::Format(arg).Split('=');

          if (parts.size() != 2)
          {
              ErrorLog("'-ss' requires an integer argument (e.g., '-ss=2').");
              cmd_line.error = true;
          }
          else {

              try {
                  int val = std::stoi(parts[1]);
                  val = std::clamp(val, 1, 8);

                  cmd_line.config.Set("Supersampling", val);
              }
              catch (...) {
                  ErrorLog("'-ss' requires an integer argument (e.g., '-ss=2').");
                  cmd_line.error = true;
              }
          }
      }
      else if (arg == "-crtcolors" || arg.find("-crtcolors=") == 0) {

          std::vector<std::string> parts = Util::Format(arg).Split('=');

          if (parts.size() != 2)
          {
              ErrorLog("'-crtcolors' requires an integer argument (e.g., '-crtcolors=1').");
              cmd_line.error = true;
          }
          else {

              try {
                  int val = std::stoi(parts[1]);
                  val = std::clamp(val, 0, 5);

                  cmd_line.config.Set("CRTcolors", val);
              }
              catch (...) {
                  ErrorLog("'-crtcolors' requires an integer argument (e.g., '-crtcolors=1').");
                  cmd_line.error = true;
              }
          }
      }
      else if (arg == "-transparency" || arg.find("-transparency=") == 0) {

          std::vector<std::string> parts = Util::Format(arg).Split('=');

          if (parts.size() != 2)
          {
              ErrorLog("'-transparency' requires an integer argument (e.g., '-transparency=2').");
              cmd_line.error = true;
          }
          else {

              try {
                  int val = std::stoi(parts[1]);
                  val = std::clamp(val, 0, 2);

                  cmd_line.config.Set("Transparency", val);
              }
              catch (...) {
                  ErrorLog("'-transparency' requires an integer argument (e.g., '-transparency=2').");
                  cmd_line.error = true;
              }
          }
      }
      else if (arg == "-upscalemode" || arg.find("-upscalemode=") == 0) {

          std::vector<std::string> parts = Util::Format(arg).Split('=');

          if (parts.size() != 2)
          {
              ErrorLog("'-upscalemode' requires an integer argument (e.g., '-upscalemode=1').");
              cmd_line.error = true;
          }
          else {

              try {
                  int val = std::stoi(parts[1]);
                  val = std::clamp(val, 0, 3);

                  cmd_line.config.Set("UpscaleMode", val);
              }
              catch (...) {
                  ErrorLog("'-upscalemode' requires an integer argument (e.g., '-upscalemode=1').");
                  cmd_line.error = true;
              }
          }
      }
      else if (arg == "-true-hz")
        cmd_line.config.Set("RefreshRate", 57.524f);
      else if (arg == "-print-gl-info")
        cmd_line.print_gl_info = true;
      else if (arg == "-config-inputs")
        cmd_line.config_inputs = true;
      else if (arg == "-print-inputs")
        cmd_line.print_inputs = true;
#ifdef SUPERMODEL_DEBUGGER
      else if (arg == "-disable-debugger")
        cmd_line.disable_debugger = true;
      else if (arg == "-enter-debugger")
        cmd_line.enter_debugger = true;
#endif
#ifdef DEBUG
      else if (arg == "-gfx-state" || arg.find("-gfx-state=") == 0)
      {
        std::vector<std::string> parts = Util::Format(arg).Split('=');
        if (parts.size() != 2)
        {
          ErrorLog("'-gfx-state' requires a file name.");
          cmd_line.error = true;
        }
        else
          cmd_line.gfx_state = parts[1];
      }
#endif
      else
      {
        ErrorLog("Ignoring unrecognized option: %s", argv[i]);
        cmd_line.error = true;
      }
    }
    else
      cmd_line.rom_files.emplace_back(arg);
  }
  return cmd_line;
}

/*
 * main(argc, argv):
 *
 * Program entry point.
 */
#ifdef SUPERMODEL_PS5_MENU
// The run-time configuration for one game, as main() builds it at start:
// defaults, the .ini's global section, the command line, the game's section.
static bool PS5ResolveGame(const std::string &rom, const Util::Config::Node &cmdConfig, Util::Config::Node *fileConfig, Game *game, ROMSet *rom_set,
                           const std::string &want = std::string())
{
  Util::Config::Node fc("Global");
  Util::Config::Node withDefaults("Global");
  Util::Config::Node config3("Global");
  Util::Config::Node config4("Global");
  Util::Config::FromINIFile(&fc, s_configFilePath);
  Util::Config::MergeINISections(&withDefaults, DefaultConfig(), fc);
  Util::Config::MergeINISections(&config3, withDefaults, cmdConfig);
  GameLoader loader(config3["GameXMLFile"].ValueAs<std::string>());
  *game = Game();
  *rom_set = ROMSet();
  if (loader.Load(game, rom_set, rom, want))
    return false;
  Util::Config::MergeINISections(&config4, config3, fc[game->name]);
  Util::Config::MergeINISections(&s_runtime_config, config4, cmdConfig);
#ifdef SUPERMODEL_PS5_VULKAN
  PS5Station::ApplyGameSettings(*game, &s_runtime_config, s_configFilePath);   // the game's own (the shelf's This game)
#endif
  *fileConfig = fc;
  return true;
}
#endif

int main(int argc, char **argv)
{
  // Handled before anything else so that only the version is printed and nothing
  // is written to disk. The packaging scripts rely on this output.
  for (int i = 1; i < argc; i++)
  {
    if (!strcmp(argv[i], "-version") || !strcmp(argv[i], "--version"))
    {
      printf("Supermodel %s\n", SupermodelVersion().c_str());
      return 0;
    }
  }

  PS5_CRUMB("Supermodel main: start");
  Title();
  WriteDefaultConfigurationFileIfNotPresent();
  PS5_CRUMB("Supermodel main: config file ready");

  bool loadGUI = false;
#ifndef SUPERMODEL_PS5_MENU
  if (argc <= 1)
  {
    //Help();
    loadGUI = true;
  }
#endif

  // Before command line is parsed, console logging only
  SetLogger(std::make_shared<CConsoleErrorLogger>());

  // Load config and parse command line
  auto cmd_line = ParseCommandLine(argc, argv);
  if (cmd_line.error)
  {
    return 1;
  }

  if (loadGUI) {
      // Load up what settings we have so far. The complete file is passed to the GUI,
      // which edits only the global section and preserves any game-specific sections.
      // Editing the game-specific sections themselves is not supported atm but we can
      // look at this later.
      Util::Config::Node fileConfig("Global");
      Util::Config::FromINIFile(&fileConfig, s_configFilePath);

      cmd_line.rom_files = RunGUI(s_configFilePath, fileConfig);

      if (cmd_line.rom_files.empty()) {
          return 0;
      }
  }

  // Create logger as specified by command line
  auto logger = CreateLogger(cmd_line.config);
  if (!logger)
  {
    ErrorLog("Unable to initialize logging system.");
    return 1;
  }
  SetLogger(logger);
  InfoLog("Supermodel Version %s", SupermodelVersion().c_str());
  InfoLog("Started as:");
  for (int i = 0; i < argc; i++)
    InfoLog("  argv[%d] = %s", i, argv[i]);

  // Finish processing command line
  if (cmd_line.print_help)
  {
    Help();
    return 0;
  }
  if (cmd_line.print_gl_info)
  {
    // Use command line options so we can select the 3D engine for which to print GL info
    Util::Config::MergeINISections(&s_runtime_config, DefaultConfig(), cmd_line.config);

    // We must exit after this because CreateGLScreen() is used
    PrintGLInfo(true, false, false);
    return 0;
  }

#ifdef DEBUG
  s_gfxStatePath.assign(cmd_line.gfx_state);
#endif
  bool print_games = cmd_line.print_games;
  bool output_dat = !cmd_line.output_dat.empty();
  bool rom_specified = !cmd_line.rom_files.empty();
#ifndef SUPERMODEL_PS5_MENU   // the ROM picker runs once the window is up
  if (!rom_specified && !print_games && !output_dat && !cmd_line.config_inputs && !cmd_line.print_inputs)
  {
    ErrorLog("No ROM file specified.");
    return 0;
  }
#endif

  // Load game and resolve run-time config
  Game game;
  ROMSet rom_set;

  Util::Config::Node fileConfig("Global");
  {
    Util::Config::Node fileConfigWithDefaults("Global");
    Util::Config::Node config3("Global");
    Util::Config::Node config4("Global");
    Util::Config::FromINIFile(&fileConfig, s_configFilePath);
    Util::Config::MergeINISections(&fileConfigWithDefaults, DefaultConfig(), fileConfig); // apply .ini file's global section over defaults
    Util::Config::MergeINISections(&config3, fileConfigWithDefaults, cmd_line.config);    // apply command line overrides
    if (rom_specified || print_games || output_dat)
    {
      std::string xml_file = config3["GameXMLFile"].ValueAs<std::string>();
      GameLoader loader(xml_file);
      if (print_games)
      {
        PrintGameList(xml_file, loader.GetGames());
        return 0;
      }
      if (output_dat)
      {
        if (WriteDATFile(cmd_line.output_dat, loader))
          return 1;
        printf("Wrote %s.\n", cmd_line.output_dat.c_str());
        return 0;
      }
      if (loader.Load(&game, &rom_set, *cmd_line.rom_files.begin()))
        return 1;
      Util::Config::MergeINISections(&config4, config3, fileConfig[game.name]);   // apply game-specific config
    }
    else
      config4 = config3;
    Util::Config::MergeINISections(&s_runtime_config, config4, cmd_line.config);  // apply command line overrides once more
  }
  LogConfig(s_runtime_config);

  // Initialize SDL (individual subsystems get initialized later)
  PS5_CRUMB("Supermodel main: SDL_Init(0)");
  if (SDL_Init(0) != 0)
  {
    ErrorLog("Unable to initialize SDL: %s\n", SDL_GetError());
    return 1;
  }

  // Flag as DPI-aware, otherwise the window content might be scaled by some graphics drivers
  SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "system");

  // Begin initializing various subsystems...
  int exitCode = 0;
  IEmulator *Emu = nullptr;
  std::shared_ptr<CNetServer> netServer;
  std::shared_ptr<CInputSystem> InputSystem;
  CInputs *Inputs = nullptr;
  COutputs *Outputs = nullptr;
  std::unique_ptr<CConsoleInput> consoleInput;  // must outlive emulator and debugger
#ifdef SUPERMODEL_DEBUGGER
  std::shared_ptr<Debugger::CSupermodelDebugger> Debugger;
#endif // SUPERMODEL_DEBUGGER
  std::string selectedInputSystem = s_runtime_config["InputSystem"].ValueAs<std::string>();

  aaValue = s_runtime_config["Supersampling"].ValueAs<int>();
  CRTcolors = (CRTcolor)s_runtime_config["CRTcolors"].ValueAs<int>();

  // Create a window
#ifdef SUPERMODEL_PS5
  // The PS5 OpenGL driver's SDL backend accepts only one fixed 1920x1080 window.
  xRes = 1920;
  yRes = 1080;
#else
  xRes = 496;
  yRes = 384;
#endif
  if (Result::OKAY != CreateGLScreen(s_runtime_config["New3DEngine"].ValueAs<bool>(), "Supermodel", false, &xOffset, &yOffset, &xRes, &yRes, &totalXRes, &totalYRes, false, false))
  {
    exitCode = 1;
    goto Exit;
  }

  // Create Crosshair
#ifndef SUPERMODEL_PS5_VULKAN   // (no crosshairs in the Vulkan build yet)
  s_crosshair = new CCrosshair(s_runtime_config);
  if (s_crosshair->Init() != Result::OKAY)
  {
      ErrorLog("Unable to load bitmap crosshair texture\n");
      exitCode = 1;
      goto Exit;
  }
#endif

  // Create input system
  PS5_CRUMB("Supermodel main: input system");
  if (selectedInputSystem == "sdl")
    InputSystem = std::shared_ptr<CInputSystem>(new CSDLInputSystem(s_runtime_config, false));
  else if (selectedInputSystem == "sdlgamepad")
    InputSystem = std::shared_ptr<CInputSystem>(new CSDLInputSystem(s_runtime_config, true));
#ifdef SUPERMODEL_WIN32
  else if (selectedInputSystem == "dinput")
    InputSystem = std::shared_ptr<CInputSystem>(new CDirectInputSystem(s_runtime_config, s_window, false, false));
  else if (selectedInputSystem == "xinput")
    InputSystem = std::shared_ptr<CInputSystem>(new CDirectInputSystem(s_runtime_config, s_window, false, true));
  else if (selectedInputSystem == "rawinput")
    InputSystem = std::shared_ptr<CInputSystem>(new CDirectInputSystem(s_runtime_config, s_window, true, false));
#endif // SUPERMODEL_WIN32
  else
  {
    ErrorLog("Unknown input system: %s\n", selectedInputSystem.c_str());
    exitCode = 1;
    goto Exit;
  }

#ifdef SUPERMODEL_PS5_VULKAN
  // a Logitech G29, when one is connected, as player 1's pad (PS5Wheel.h)
  PS5Wheel::Start(s_configFilePath);
#endif

  // Create inputs from input system (configuring them if required)
  PS5_CRUMB("Supermodel main: inputs");
  Inputs = new CInputs(InputSystem);
  if (!Inputs->Initialize())
  {
    ErrorLog("Unable to initalize inputs.\n");
    exitCode = 1;
    goto Exit;
  }

  // NOTE: fileConfig is passed so that the global section is used for input settings
  // and because this function may write out a new config file, which must preserve
  // all sections. We don't want to pollute the output with built-in defaults.
  PS5_CRUMB("Supermodel main: configure inputs");
  if (ConfigureInputs(Inputs, &fileConfig, &s_runtime_config, game, cmd_line.config_inputs) != Result::OKAY)
  {
    exitCode = 1;
    goto Exit;
  }
  PS5_CRUMB("Supermodel main: inputs ready");
  int connectedPads;   // not initialised here: the gotos to Exit cross it
  connectedPads = InputSystem->GetNumJoysticks();

  if (cmd_line.print_inputs)
  {
    Inputs->PrintInputs(NULL);
    InputSystem->PrintSettings();
  }

#ifndef SUPERMODEL_PS5_MENU
  if (!rom_specified)
    goto Exit;
#endif

  // Create outputs
  {
    std::string outputs = s_runtime_config["Outputs"].ValueAs<std::string>();
    if (outputs == "none")
      Outputs = NULL;
    else if (outputs == "net")
    {
        CNetOutputs* netOutputs = new CNetOutputs();
        if (s_runtime_config["OutputsWithLF"].ValueAs<bool>())
            netOutputs->SetFrameEnding(std::string("\r\n"));
        netOutputs->SetTcpPort(s_runtime_config["OutputsTCPPort"].ValueAs<unsigned int>());
        netOutputs->SetUdpBroadcastPort(s_runtime_config["OutputsUDPBroadcastPort"].ValueAs<unsigned int>());
        Outputs = (COutputs*)netOutputs;
#ifdef SUPERMODEL_WIN32
    } else if (outputs == "win") {
      Outputs = new CWinOutputs();
#endif // SUPERMODEL_WIN32
    }
    else
    {
      ErrorLog("Unknown outputs: %s\n", outputs.c_str());
      exitCode = 1;
      goto Exit;
    }
  }

  // Initialize outputs
  if (Outputs != NULL && !Outputs->Initialize())
  {
    ErrorLog("Unable to initialize outputs.\n");
    exitCode = 1;
    goto Exit;
  }

#ifdef SUPERMODEL_PS5_MENU
  // ROM picker and "Change game": the window, inputs and outputs stay; each
  // game gets its own configuration (the .ini read again) and emulator.
  PS5_CRUMB("Supermodel main: menu");
  if (!PS5Menu::Init(s_window))
  {
    exitCode = 1;
    goto Exit;
  }
  bool showMainMenu;   // not initialised here: the gotos to Exit cross it
  showMainMenu = !rom_specified;   // at start; "Change game" goes straight to the game list
#ifdef SUPERMODEL_PS5_VULKAN
  // The shelf (StubStation's interface) is Supermodel's only menu: its games,
  // its settings, and leaving it quits
  s_ps5FromShelf = true;
  showMainMenu = false;
#endif
  for (bool firstGame = true; ; firstGame = false)
  {
  if (!firstGame || !rom_specified)
  {
    std::string error;
    bool started = false;
    if (s_ps5Restart)
    {
      // the same game again, with its settings as they are now
      s_ps5Restart = false;
#ifdef SUPERMODEL_PS5_VULKAN
      PS5Station::ShowLoading("Loading", -1.0f, "Starting the game", "", "", false);
#endif
      started = PS5ResolveGame(s_ps5ROM, cmd_line.config, &fileConfig, &game, &rom_set, s_ps5Want);
      if (!started)
        error = "Could not start the game again.";
    }
    while (!started)
    {
      std::string romDir = FileSystemPath::GetPath(FileSystemPath::ROMs);
      while (!romDir.empty() && romDir.back() == '/')
        romDir.pop_back();
      const std::string lastFile = Util::Format() << FileSystemPath::GetPath(FileSystemPath::Config) << "last-rom.txt";
      std::string last;
      if (FILE *f = fopen(lastFile.c_str(), "r"))
      {
        char buf[512] = {};
        if (fgets(buf, sizeof(buf), f))
          last = buf;
        fclose(f);
        while (!last.empty() && (last.back() == '\n' || last.back() == '\r'))
          last.pop_back();
      }
      auto sources = [&]() {
        PS5Menu::Sources src;
        src.romDir = romDir;
        src.configDir = FileSystemPath::GetPath(FileSystemPath::Config);
        src.nfsURL = PS5Ini::GetGlobal(s_configFilePath, "NFSShare");
        src.nfsFolder = PS5Ini::GetGlobal(s_configFilePath, "NFSROMFolder");
        src.source = PS5Ini::GetGlobal(s_configFilePath, "ROMSource");
        src.iniPath = s_configFilePath;
        return src;
      };
      if (showMainMenu)
      {
        bool play;
        {
          GameLoader loader(s_runtime_config["GameXMLFile"].ValueAs<std::string>());
#ifdef SUPERMODEL_PS5_VULKAN
          play = PS5Menu::MainMenu(sources(), loader.GetGames(), &s_runtime_config, &s_ps5FromShelf);
#else
          play = PS5Menu::MainMenu(sources(), loader.GetGames(), &s_runtime_config);
#endif
        }
        if (!play)
          goto Exit;
        showMainMenu = false;
      }
      std::string rom;
      bool back = false;
#ifdef SUPERMODEL_PS5_VULKAN
      if (s_ps5FromShelf)
      {
        // StubStation's shelf: a game picked there, or Supermodel quits
        if (!error.empty())
          PS5Menu::Ask("Could not start the game", error, { "Back to the shelf" });
        error.clear();
        GameLoader loader(s_runtime_config["GameXMLFile"].ValueAs<std::string>());
        if (!PS5Station::Run(sources(), loader, &s_runtime_config, &rom, &error))
          goto Exit;   // left the shelf: Supermodel quits
        {
          // the messages over the game in the shelf's look
          const PS5Station::Look look = PS5Station::GetLook();
          PS5Menu::SetLook(look.fontRegular, look.pill, look.text, look.focus);
        }
        if (rom.empty())
          continue;   // not copied from the share: the error, then the shelf
      }
      else
#endif
      {
        GameLoader loader(s_runtime_config["GameXMLFile"].ValueAs<std::string>());
        rom = PS5Menu::PickROM(sources(), loader.GetGames(), last, error, &back);
      }
      if (back)
      {
        showMainMenu = true;
        error.clear();
        continue;
      }
      if (rom.empty())
        goto Exit;
      if (FILE *f = fopen(lastFile.c_str(), "w"))
      {
        fprintf(f, "%s\n", rom.substr(rom.find_last_of('/') + 1).c_str());
        fclose(f);
      }
      // A merged set (MAME's: a parent and its clones in the parent's zip):
      // which of its games, when it holds more than one whole
      std::string want;
      {
        GameLoader loader(s_runtime_config["GameXMLFile"].ValueAs<std::string>());
        const std::vector<std::string> whole = loader.CompleteGamesInZip(rom);
        // a zip named after one of its games is that game (powsledm.zip holds
        // the relay's files too): no question
        std::string stem = rom.substr(rom.find_last_of('/') + 1);
        if (stem.size() > 4)
          stem.resize(stem.size() - 4);
        for (char &c : stem)
          c = char(tolower((unsigned char) c));
        if (whole.size() > 1 && std::find(whole.begin(), whole.end(), stem) != whole.end())
          want = stem;
        else if (whole.size() > 1)
        {
          const auto &known = loader.GetGames();
          std::vector<std::string> labels;
          std::string title;
          for (const auto &name : whole)
          {
            auto it = known.find(name);
            std::string label = it == known.end() ? name : it->second.title;
            if (it != known.end() && !it->second.version.empty())
              label += " (" + it->second.version + ")";
            labels.push_back(label + "  [" + name + "]");
            if (title.empty() && it != known.end())
              title = it->second.title;
          }
          printf("[ps5] %s holds %zu whole games: asking which\n", rom.c_str(), whole.size());
          const int pick = PS5Menu::Ask(title.empty() ? "Which version?" : title,
                                        "This zip is a merged set: it holds these versions. Which one?", labels);
          if (pick < 0)
            continue;   // back to the shelf or the game list
          want = whole[pick];
        }
      }
      if (PS5ResolveGame(rom, cmd_line.config, &fileConfig, &game, &rom_set, want))
      {
        s_ps5ROM = rom;
        s_ps5Want = want;
        break;
      }
      {
        const std::string zip = rom.substr(rom.find_last_of('/') + 1), missing = GameLoader::LastMissing();
        error = missing.empty() ? "Could not load " + zip + ": see Log/Supermodel.log for the missing files."
                                : zip + " lacks files Supermodel needs (" + missing + "). A ROM set from an older MAME "
                                  "can lack them: a current MAME set has them.";
      }
    }
  }
  // A joystick game (Star Wars Trilogy) without its drive board ROM waits
  // for the board forever: offer the MAME set, or made-up board replies.
  if (game.driveboard_type == Game::DRIVE_BOARD_JOYSTICK && !rom_set.get_rom("driveboard_program").size)
  {
    std::string text = game.title + " needs the joystick (force feedback) board's ROM, which this zip does not have"
      + (game.name.rfind("swtrilgy", 0) == 0 ? std::string(" (epr-21119.ic8)") : std::string()) + ". "
      "Without it the game waits at \"WAIT SETUP THIS FEEDBACK LEVER\".\n\n"
      "The MAME ROM set for this game includes it: use that zip.\n\n"
      "Or start with a simulated board, which makes up the board's replies: no force feedback, and the game may still not start.";
    int choice = PS5Menu::Ask("Drive board ROM missing", text, { "Back to the game list", "Start with a simulated board", "Start anyway" });
    if (choice < 0)
      goto Exit;
    if (choice == 0)
      continue;
    if (choice == 1)
      s_runtime_config.Set("DriveBoardSimulate", true);
  }
  LogConfig(s_runtime_config);
  aaValue = s_runtime_config["Supersampling"].ValueAs<int>();
  CRTcolors = (CRTcolor)s_runtime_config["CRTcolors"].ValueAs<int>();
  // (a controller connected while the menu was open plays too)
  connectedPads = InputSystem->RefreshJoysticks(s_runtime_config["LinkedPlayers"].ValueAs<int>() == 0);
  ConfigureInputs(Inputs, &fileConfig, &s_runtime_config, game, false);
#ifdef SUPERMODEL_PS5_VULKAN
  ApplyButtons(Inputs, game);
#endif
#endif

  // Network server: for the net board, and for the programs that connect to
  // the PRO-1000. If it cannot listen, emulation continues.
  if (game.platform == Game::PLATFORM_PRO1000 || (game.netboard_present && s_runtime_config["Network"].ValueAs<bool>()))
  {
    netServer = std::make_shared<CNetServer>(s_runtime_config["PortIn"].ValueAs<unsigned>(), "Supermodel " + SupermodelVersion() + " (" + game.name + ")");
    netServer->Start();
  }

  // Console input is created only when something reads it: the emulated
  // machine's serial console (PRO-1000) and/or the debugger
  {
    bool needConsoleInput = game.platform == Game::PLATFORM_PRO1000;
#ifdef SUPERMODEL_DEBUGGER
    needConsoleInput |= !cmd_line.disable_debugger;
#endif // SUPERMODEL_DEBUGGER
    if (needConsoleInput)
      consoleInput = std::make_unique<CConsoleInput>();
  }

  // Linked cabinets on a split screen: the number set, or one for each
  // controller switched on as the game starts
  int players;   // not initialised here: the gotos to Exit cross it
  players = s_runtime_config["LinkedPlayers"].ValueAs<int>();
  if (players == 0 && s_runtime_config["Network"].ValueAs<bool>())
    players = 1;   // linked to other computers instead
  else if (players == 0)
  {
    players = connectedPads == ANY_JOYSTICK ? 1 : std::clamp(connectedPads, 1, 4);
    printf("Split screen: %d controller(s) connected, %d player(s)\n", connectedPads == ANY_JOYSTICK ? 1 : connectedPads, players);
  }

#ifdef SUPERMODEL_PS5_MENU
  s_ps5Players = players;
  s_ps5PlayersSetting = s_runtime_config["LinkedPlayers"].ValueAs<int>();
#endif

  // Create emulator for the appropriate platform
#ifdef DEBUG
  if (!s_gfxStatePath.empty())
    Emu = new CModel3GraphicsState(s_runtime_config, s_gfxStatePath);
  else
#endif
  if (game.platform == Game::PLATFORM_PRO1000)
    Emu = new CPro1000(s_runtime_config, consoleInput ? consoleInput->CreateInput() : nullptr, netServer);
  else if (game.platform == Game::PLATFORM_MODEL1)
  {
    if (players > 1 && CLinkedModel1::MaxPlayers(game))
      Emu = new CLinkedModel1(s_runtime_config, Inputs, Outputs, unsigned(players));
    else
      Emu = new CModel1(s_runtime_config, Inputs, Outputs, netServer);
  }
  else if (game.platform == Game::PLATFORM_MODEL2)
  {
    if (players > 1 && CLinkedModel2::MaxPlayers(game))
      Emu = new CLinkedModel2(s_runtime_config, Inputs, Outputs, unsigned(players));
    else
      Emu = new CModel2(s_runtime_config, Inputs, Outputs, netServer);
  }
  else if (game.platform == Game::PLATFORM_SYSTEM32)
  {
    if (players > 1 && CLinkedSystem32::MaxPlayers(game))
      Emu = new CLinkedSystem32(game, s_runtime_config, Inputs, Outputs, unsigned(players));
    else
      Emu = new CSystem32(s_runtime_config, Inputs, Outputs, netServer);
  }
  else
  {
    if (players > 1 && CLinkedModel3::MaxPlayers(game))
      Emu = new CLinkedModel3(s_runtime_config, Inputs, Outputs, unsigned(players));
    else
      Emu = new CModel3(s_runtime_config, Inputs, Outputs, netServer);
  }

#ifdef SUPERMODEL_DEBUGGER
  // Create Supermodel debugger unless debugging is disabled
  if (!cmd_line.disable_debugger)
  {
    Debugger = std::make_shared<Debugger::CSupermodelDebugger>(Emu, Inputs, logger);
    if (consoleInput)
      Debugger->AttachConsoleInput(consoleInput->CreateInput());
    // If -enter-debugger option was set force debugger to break straightaway
    if (cmd_line.enter_debugger)
      Debugger->ForceBreak(true);
  }
  // Fire up Supermodel with debugger
  exitCode = Supermodel(game, &rom_set, Emu, Inputs, Outputs, Debugger);
#else
  // Fire up Supermodel
  exitCode = Supermodel(game, &rom_set, Emu, Inputs, Outputs);
#endif // SUPERMODEL_DEBUGGER
  delete Emu;
#ifdef SUPERMODEL_PS5_MENU
  Emu = nullptr;
  netServer.reset();
  consoleInput.reset();
  if (exitCode || !s_ps5ChangeGame)
    break;
  game = Game();
  rom_set = ROMSet();
  }
#endif

Exit:
#ifdef SUPERMODEL_PS5_MENU
  delete Emu;   // left by an error inside the game loop
  PS5Menu::Shutdown();
#endif
  netServer.reset();
  delete Inputs;
  delete Outputs;
#ifndef SUPERMODEL_PS5_VULKAN
  delete s_crosshair;
#endif
  DestroyGLScreen();
  SDL_Quit();

  if (exitCode)
    InfoLog("Program terminated due to an error.");
  else
    InfoLog("Program terminated normally.");

  return exitCode;
}

