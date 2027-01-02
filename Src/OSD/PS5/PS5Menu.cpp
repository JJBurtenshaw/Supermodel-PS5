/*
 * Supermodel PS5 port: controller menus drawn with Dear ImGui.
 * See PS5Menu.h.
 */
#include "PS5Menu.h"
#include "PS5IniEdit.h"
#include "PS5Nfs.h"
#ifdef SUPERMODEL_PS5_VULKAN
#include "PS5Gyro.h"
#include "PS5Wheel.h"
#endif

#include <SDL.h>
#ifndef SUPERMODEL_PS5_VULKAN
#include <GL/glew.h>
#endif
#include <dirent.h>
#include <sys/stat.h>
#include <cerrno>

#include <algorithm>
#include <cfloat>
#include <map>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Pkgs/imgui/imgui.h"
#ifdef SUPERMODEL_PS5_VULKAN
#include "Pkgs/imgui/imgui_impl_vulkan.h"
#include "OSD/PS5/Vulkan/VkPresenter.h"
#include "OSD/PS5/Vulkan/VkVideo.h"
#else
#include "Pkgs/imgui/imgui_impl_opengl3.h"
#endif
#include "Pkgs/imgui/imgui_impl_sdl2.h"
#include "Version.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "Pkgs/stb_image.h"

std::string PS5AppFile(const std::string &relative);   // PS5Main.cpp: a file of the app's package, where it can be read
#include "PS5Logo.h"

extern int g_ps5Test3D;   // Src/Graphics/New3D/New3D.cpp

extern void PS5Crumb(const char *msg);

namespace
{
  SDL_Window *s_window = nullptr;
  ImTextureID s_logoTex = 0;     // the Supermodel icon (main menu)
  int s_logoW = 0, s_logoH = 0;
  bool s_ready = false;
  bool s_open = false;
  bool s_takeInput = false;      // a menu is up: SDL events go to ImGui
  bool s_gate = false;           // Cross/Circle still held from before the menu: no selecting yet
  int s_focusFirst = 0;          // frames left to put the cursor on the page's first item
                                 // (a few: a window is not focusable on its first frame)
  PS5Menu::Action s_action = PS5Menu::Action::None;
  std::string s_status;
  float s_refreshChoice = 0.0f;   // frame rate shown in Settings (0: not read yet)
  uint32_t s_statusUntil = 0;

  // Messages over the game in the Station's style (its toasts): a pill at
  // the bottom in the shelf's theme (SetLook), sliding up and fading out
  ImFont *s_lookFont = nullptr;
  std::string s_lookFontPath;
  uint32_t s_lookPill = 0xf0202430, s_lookText = 0xffffffff, s_lookFocus = 0xff4da3ff;
  std::string s_toast;
  uint32_t s_toastStart = 0, s_toastUntil = 0;
  uint32_t s_helpStart = 0, s_helpUntil = 0;   // ShowGameHelp
  bool s_helpTestMenu = false;                   // (with the D-pad's Test and Service)
  std::string s_tipTitle;                        // ShowTip
  std::vector<std::string> s_tipLines;
  uint32_t s_tipStart = 0, s_tipUntil = 0;
  bool s_tipCrossHeld = false;                    // Cross was down as the tip came up (not taken as closing it)

  ImU32 FromARGB(uint32_t c, float alpha = 1.0f)
  {
    const unsigned a = (unsigned) (((c >> 24) & 0xff) * alpha);
    return IM_COL32((c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff, a);
  }

  enum class Page { Main, Settings, ConfirmQuit };
  Page s_page = Page::Main;

  constexpr float kFontSize = 34.0f;

  // ---- the menu's drawing: OpenGL, or Vulkan (Src/OSD/PS5/Vulkan) ---------
#ifdef SUPERMODEL_PS5_VULKAN
  // Dear ImGui's Vulkan backend draws in the presenter's render pass, after
  // the game's picture (VkVideo's overlay); a frame's draw data is drawn once.
  bool s_drawPending = false;
  std::map<ImTextureID, PS5Vk::Texture> s_textures;

  PFN_vkVoidFunction VkLoader(const char *name, void *instance)
  {
    auto get = (PFN_vkGetInstanceProcAddr)PS5Vk::GetInstanceProcAddr();
    return get((VkInstance)instance, name);
  }

  void VkOverlay(void *commandBuffer, void *)
  {
    if (!s_drawPending)
      return;
    s_drawPending = false;
    if (ImDrawData *data = ImGui::GetDrawData())
      ImGui_ImplVulkan_RenderDrawData(data, (VkCommandBuffer)commandBuffer);
  }

  bool PlatformInit(SDL_Window *window)
  {
    return ImGui_ImplSDL2_InitForOther(window);
  }

  bool RendererInit()
  {
    PS5Vk::Handles h = PS5Vk::GetHandles();
    if (!h.device)
    {
      printf("[ps5-menu] the Vulkan screen isn't open\n");
      return false;
    }
    if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_3, VkLoader, h.instance))
    {
      printf("[ps5-menu] ImGui: Vulkan functions not found\n");
      return false;
    }
    ImGui_ImplVulkan_InitInfo info = {};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = (VkInstance)h.instance;
    info.PhysicalDevice = (VkPhysicalDevice)h.gpu;
    info.Device = (VkDevice)h.device;
    info.QueueFamily = h.queueFamily;
    info.Queue = (VkQueue)h.queue;
    info.DescriptorPoolSize = 64;
    info.MinImageCount = 2;
    info.ImageCount = h.imageCount < 2 ? 2 : h.imageCount;
    // Drawn inside the presenter's (or the Model 3 renderer's) dynamic rendering of the screen's image.
    static VkFormat colorFormat;
    colorFormat = (VkFormat)h.colorFormat;
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &colorFormat;
    PS5Crumb("menu: ImGui_ImplVulkan_Init");
    if (!ImGui_ImplVulkan_Init(&info))
    {
      printf("[ps5-menu] ImGui_ImplVulkan_Init failed\n");
      return false;
    }
    PS5VkVideo::SetOverlay(VkOverlay, nullptr);
    return true;
  }

  void RendererShutdown()
  {
    PS5VkVideo::SetOverlay(nullptr, nullptr);
    for (auto &t : s_textures)
    {
      ImGui_ImplVulkan_RemoveTexture((VkDescriptorSet)t.first);
      PS5Vk::FreeTexture(&t.second);
    }
    s_textures.clear();
    ImGui_ImplVulkan_Shutdown();
  }

  void RendererNewFrame()
  {
    ImGui_ImplVulkan_NewFrame();
  }

  void RendererDraw()
  {
    s_drawPending = true;   // drawn by VkOverlay when the frame is presented
  }

  ImTextureID MakeTexture(const unsigned char *rgba, int w, int h)
  {
    PS5Vk::Texture t;
    if (!PS5Vk::CreateTexture(rgba, w, h, &t))
      return 0;
    VkDescriptorSet set = ImGui_ImplVulkan_AddTexture((VkSampler)t.sampler, (VkImageView)t.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    s_textures[(ImTextureID)set] = t;
    return (ImTextureID)set;
  }

  void FreeTexture(ImTextureID tex)
  {
    auto it = s_textures.find(tex);
    if (it == s_textures.end())
      return;
    ImGui_ImplVulkan_RemoveTexture((VkDescriptorSet)tex);
    PS5Vk::FreeTexture(&it->second);
    s_textures.erase(it);
  }

  // A menu screen of its own: nothing of the game under it.
  void ClearScreen(int, int)
  {
    PS5VkVideo::ClearPicture();
  }

  void SwapScreen()
  {
    PS5VkVideo::EndFrame();
  }
#else
  bool PlatformInit(SDL_Window *window)
  {
    return ImGui_ImplSDL2_InitForOpenGL(window, SDL_GL_GetCurrentContext());
  }

  bool RendererInit()
  {
    return ImGui_ImplOpenGL3_Init("#version 410");
  }

  void RendererShutdown()
  {
    ImGui_ImplOpenGL3_Shutdown();
  }

  void RendererNewFrame()
  {
    ImGui_ImplOpenGL3_NewFrame();
  }

  void RendererDraw()
  {
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  }

  ImTextureID MakeTexture(const unsigned char *rgba, int w, int h)
  {
    GLuint tex = 0;
    GLint prev = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindTexture(GL_TEXTURE_2D, GLuint(prev));
    return (ImTextureID)(intptr_t)tex;
  }

  void FreeTexture(ImTextureID tex)
  {
    GLuint t = GLuint((intptr_t)tex);
    glDeleteTextures(1, &t);
  }

  void ClearScreen(int w, int h)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    if (w > 0 && h > 0)
      glViewport(0, 0, w, h);
    glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  }

  void SwapScreen()
  {
    SDL_GL_SwapWindow(s_window);
  }
#endif

  int SDLCALL EventWatch(void *, SDL_Event *e)
  {
    // Supermodel's input system takes the SDL events off the queue, so the
    // menu sees them here, as they are queued. (Controllers are read directly.)
    if (s_ready && s_takeInput)
      ImGui_ImplSDL2_ProcessEvent(e);
    return 1;
  }

  // Input from before a menu was shown is dropped
  void StartInput()
  {
    ImGuiIO &io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputKeys();
    s_takeInput = true;
    s_gate = true;
  }

  ImGuiWindowFlags GateFlags()
  {
    return s_gate ? ImGuiWindowFlags_NoNavInputs : 0;
  }

  void WheelNavKeys();   // (below)

  void BeginFrame()
  {
    if (s_gate && PS5Menu::ButtonsReleased())
      s_gate = false;
    RendererNewFrame();
    ImGui_ImplSDL2_NewFrame();
    WheelNavKeys();
#ifdef SUPERMODEL_PS5_VULKAN
    // no SDL window: the screen's size
    ImGui::GetIO().DisplaySize = ImVec2(1920.0f, 1080.0f);
    ImGui::GetIO().DisplayFramebufferScale = ImVec2(PS5VkVideo::ScreenWidth() / 1920.0f, PS5VkVideo::ScreenHeight() / 1080.0f);
#endif
    ImGui::NewFrame();
  }

  void EndFrame()
  {
    ImGui::Render();
    RendererDraw();
  }

  bool BackPressed()
  {
    return !s_gate && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
  }

  // The G29's buttons and D-pad as an SDL game controller's (PS5Wheel.h): only
  // while a game that uses the wheel runs
  bool WheelButton(SDL_GameControllerButton b)
  {
    PS5Wheel::State w;
    if (!PS5Wheel::Get(&w))
      return false;
    switch (b)
    {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:    return w.up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  return w.down;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  return w.left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return w.right;
    default:                               break;
    }
    // w.buttons counts buttons the way Supermodel's inputs do
    // (CSDLInputSystem::IsJoyButPressed), which isn't SDL's order past Y
    int n;
    switch (b)
    {
    case SDL_CONTROLLER_BUTTON_A:             n = 0; break;
    case SDL_CONTROLLER_BUTTON_B:             n = 1; break;
    case SDL_CONTROLLER_BUTTON_X:             n = 2; break;
    case SDL_CONTROLLER_BUTTON_Y:             n = 3; break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  n = 4; break;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: n = 5; break;
    case SDL_CONTROLLER_BUTTON_BACK:          n = 6; break;
    case SDL_CONTROLLER_BUTTON_START:         n = 7; break;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK:     n = 8; break;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK:    n = 9; break;
    default:                                  return false;
    }
    return (w.buttons & (1u << n)) != 0;
  }

  // The wheel's presses into ImGui's gamepad keys, after the SDL backend has
  // set the DualSense's: a key the wheel holds is down, and is let go of when
  // the wheel lets go (the pad's own state comes back with the next frame)
  void WheelNavKeys()
  {
    static const struct { SDL_GameControllerButton button; ImGuiKey key; } map[] = {
      { SDL_CONTROLLER_BUTTON_DPAD_UP, ImGuiKey_GamepadDpadUp },
      { SDL_CONTROLLER_BUTTON_DPAD_DOWN, ImGuiKey_GamepadDpadDown },
      { SDL_CONTROLLER_BUTTON_DPAD_LEFT, ImGuiKey_GamepadDpadLeft },
      { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, ImGuiKey_GamepadDpadRight },
      { SDL_CONTROLLER_BUTTON_A, ImGuiKey_GamepadFaceDown },     // Cross
      { SDL_CONTROLLER_BUTTON_B, ImGuiKey_GamepadFaceRight },    // Circle
      { SDL_CONTROLLER_BUTTON_X, ImGuiKey_GamepadFaceLeft },     // Square
      { SDL_CONTROLLER_BUTTON_Y, ImGuiKey_GamepadFaceUp },       // Triangle
      { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, ImGuiKey_GamepadL1 },
      { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, ImGuiKey_GamepadR1 },
      { SDL_CONTROLLER_BUTTON_START, ImGuiKey_GamepadStart },
    };
    static bool held[sizeof(map) / sizeof(map[0])] = {};
    ImGuiIO &io = ImGui::GetIO();
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
    {
      const bool down = WheelButton(map[i].button);
      if (down || held[i])
        io.AddKeyEvent(map[i].key, down);
      held[i] = down;
    }
  }

  bool AnyControllerButton(SDL_GameControllerButton b)
  {
    if (WheelButton(b))
      return true;
    for (int j = 0; j < SDL_NumJoysticks(); j++)
    {
      SDL_GameController *gc = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(j));
      if (gc && SDL_GameControllerGetButton(gc, b))
        return true;
    }
    return false;
  }

  // Before the item that should get the cursor when a page opens
  void FocusHere(int *frames)
  {
    if (*frames > 0)
    {
      ImGui::SetKeyboardFocusHere();
      ImGui::SetNavCursorVisible(true);
      if (!s_gate)
        (*frames)--;
    }
  }

  // A key of the on-screen keyboard. ImGui also presses the focused button
  // with Triangle (its "text input" button), which here switches capitals.
  bool KeyButton(const char *label, const ImVec2 &size)
  {
    return ImGui::Button(label, size) && !ImGui::IsKeyDown(ImGuiKey_GamepadFaceUp);
  }

  // A full-width row; true when Cross/Enter activates it
  bool Row(const char *label)
  {
    return ImGui::Selectable(label, false, 0, ImVec2(0, kFontSize * 1.5f));
  }

  // A full-width row with a value on the right that Left/Right (or Cross)
  // changes. Returns -1, 0 or +1.
  int ValueRow(const char *label, const char *value)
  {
    ImGui::PushID(label);
    bool activated = ImGui::Selectable("##row", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, kFontSize * 1.5f));
    bool focused = ImGui::IsItemFocused();
    ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float y = min.y + (max.y - min.y - ImGui::GetFontSize()) * 0.5f;
    float pad = ImGui::GetStyle().FramePadding.x;
    dl->AddText(ImVec2(min.x + pad, y), ImGui::GetColorU32(ImGuiCol_Text), label);
    std::string v = std::string("<  ") + value + "  >";
    float w = ImGui::CalcTextSize(v.c_str()).x;
    dl->AddText(ImVec2(max.x - pad - w, y), ImGui::GetColorU32(focused ? ImGuiCol_Text : ImGuiCol_TextDisabled), v.c_str());
    ImGui::PopID();

    int delta = 0;
    if (activated)
      delta = +1;
    if (focused)
    {
      if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
        delta = -1;
      else if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) || ImGui::IsKeyPressed(ImGuiKey_RightArrow))
        delta = +1;
    }
    return delta;
  }

  void Save(const PS5Menu::Context &ctx, const char *key, const std::string &value)
  {
    if (!PS5Ini::SetGlobal(ctx.iniPath, { { key, value } }))
      PS5Menu::SetStatus("Could not save Supermodel.ini");
    else
      printf("[ps5-menu] %s = %s saved\n", key, value.c_str());
  }

  void SetPage(Page p)
  {
    s_page = p;
    s_focusFirst = 3;
  }

  void Status()
  {
    if (!s_status.empty() && SDL_GetTicks() < s_statusUntil)
    {
      ImGui::Spacing();
      ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", s_status.c_str());
    }
  }

  // A centred window of the given width that sizes its height to the content
  bool BeginPanel(const char *id, float width)
  {
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, io.DisplaySize.y - 60));   // taller pages scroll
    if (s_focusFirst > 0)
      ImGui::SetNextWindowFocus();
    return ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | GateFlags());
  }

  void Heading(const char *text)
  {
    ImGui::PushFont(nullptr, kFontSize * 1.3f);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::Separator();
    ImGui::Spacing();
  }

  void DrawMain(const PS5Menu::Context &ctx)
  {
    std::string title = ctx.game ? ctx.game->title : std::string("Paused");
    Heading(title.c_str());

    FocusHere(&s_focusFirst);
    if (Row("Resume"))
      PS5Menu::Close();
    // (no Insert coin: the touchpad puts a coin in)
    if (Row("Test menu"))
    {
      s_action = PS5Menu::Action::TestButton;
      PS5Menu::Close();
    }
#ifdef SUPERMODEL_PS5_VULKAN
    if (Row("Take screenshot"))
    {
      s_action = PS5Menu::Action::Screenshot;
      PS5Menu::Close();
    }
#endif
    if (ctx.saveSlot)
    {
      char slot[8];
      snprintf(slot, sizeof(slot), "%d", *ctx.saveSlot);
      int d = ValueRow("Save slot", slot);
      if (d)
        *ctx.saveSlot = (*ctx.saveSlot + d + 10) % 10;
    }
    if (Row("Save state"))
      s_action = PS5Menu::Action::SaveState;
    if (Row("Load state"))
      s_action = PS5Menu::Action::LoadState;   // Main.cpp closes the menu once loaded
    if (Row("Reset game"))
    {
      s_action = PS5Menu::Action::Reset;
      PS5Menu::Close();
    }
    if (Row("Settings"))
      SetPage(Page::Settings);
    if (Row("Change game"))
    {
      s_action = PS5Menu::Action::ChangeGame;
      PS5Menu::Close();
    }
    if (Row("Quit Supermodel"))
      SetPage(Page::ConfirmQuit);

    Status();
    ImGui::Spacing();
    ImGui::TextDisabled("Circle or hold L3+R3: resume");

    if (BackPressed())
      PS5Menu::Close();
  }

  // The video and sound settings, shared by the in-game Settings page and the
  // main menu's Options page. A change is applied to ctx.config and saved.
  void SettingsRows(const PS5Menu::Context &ctx)
  {
    Util::Config::Node &cfg = *ctx.config;
    struct Toggle { const char *label, *key; };
    static const Toggle toggles[] = {
      { "Widescreen (3D)", "WideScreen" },
      { "Wide background (2D)", "WideBackground" },
      { "Stretch to fill screen", "Stretch" },
    };
    for (auto &t : toggles)
    {
      bool on = cfg[t.key].ValueAs<bool>();
      if (ValueRow(t.label, on ? "On" : "Off"))
      {
        on = !on;
        cfg.Get(t.key).SetValue(on);
        Save(ctx, t.key, on ? "1" : "0");
        s_action = PS5Menu::Action::VideoChanged;
      }
    }

    // Choices from a list: left/right step through them
    struct Choice { const char *label, *key; std::vector<const char *> names; int first; };
    static const Choice choices[] = {
      { "Supersampling", "Supersampling", { "Off (1080p)", "2x (4K)", "3x", "4x" }, 1 },
      { "2D upscaling", "UpscaleMode", { "Sharp pixels", "Biquintic", "Bilinear", "Bicubic" }, 0 },
      { "CRT colours", "CRTcolors", { "Off", "ARI/D93 (Japan)", "PVM 20M2U/D93", "BT601 525/D93", "BT601 525/D65 (US)", "BT601 625/D65 (Europe)" }, 0 },
    };
    for (auto &c : choices)
    {
      int n = int(c.names.size());
      int v = cfg[c.key].ValueAs<int>() - c.first;
      v = std::max(0, std::min(n - 1, v));
      int d = ValueRow(c.label, c.names[v]);
      if (d)
      {
        v = (v + d + n) % n;
        cfg.Get(c.key).SetValue(v + c.first);
        Save(ctx, c.key, std::to_string(v + c.first));
        if (!strcmp(c.key, "Supersampling"))
          Save(ctx, "SupersamplingChosen", "1");   // no longer set from the TV's resolution
        s_action = PS5Menu::Action::VideoChanged;
      }
    }

    {
      // the sound board's timing is set when a game starts, so a change is
      // saved and used from the next game start; the row shows the saved choice
      if (s_refreshChoice == 0.0f)
        s_refreshChoice = cfg["RefreshRate"].ValueAs<float>();
      bool arcade = s_refreshChoice < 59.0f;
      if (ValueRow("Frame rate", arcade ? "57.524 Hz (arcade)" : "60 Hz"))
      {
        arcade = !arcade;
        s_refreshChoice = arcade ? 57.524f : 60.0f;
        Save(ctx, "RefreshRate", arcade ? "57.524" : "60");
        PS5Menu::SetStatus("Frame rate: used from the next game start");
      }
    }

    {
      // read when Supermodel starts (Src/OSD/PS5/PS5Main.cpp), so saved for the next start
      static int s_videoOut = 0;   // 0: not read yet
      if (!s_videoOut)
        s_videoOut = PS5Ini::GetGlobal(ctx.iniPath, "VideoOutRate") == "120" ? 120 : 60;
      if (ValueRow("Video output", s_videoOut == 120 ? "120 Hz (VRR)" : "60 Hz"))
      {
        s_videoOut = s_videoOut == 120 ? 60 : 120;
        Save(ctx, "VideoOutRate", std::to_string(s_videoOut));
        PS5Menu::SetStatus("Video output: used after restarting Supermodel");
      }
    }

    {
      // live: read every frame (Main.cpp's PS5VkGameOverlay)
      bool on = cfg["ShowFrameRate"].ValueAs<bool>();
      if (ValueRow("Show frame rate", on ? "On" : "Off"))
      {
        on = !on;
        cfg.Get("ShowFrameRate").SetValue(on);
        Save(ctx, "ShowFrameRate", on ? "1" : "0");
      }
    }

    const bool guns = ctx.game && (ctx.game->inputs & (Game::INPUT_GUN1 | Game::INPUT_GUN2 | Game::INPUT_ANALOG_GUN1 | Game::INPUT_ANALOG_GUN2));
    if (guns)
    {
      // live: read every frame
      static const char *names[] = { "Off", "Player 1", "Player 2", "Players 1 and 2" };
      int v = cfg["Crosshairs"].ValueAs<int>() & 3;
      if (int d = ValueRow("Crosshairs", names[v]))
      {
        v = (v + d + 4) % 4;
        cfg.Get("Crosshairs").SetValue(v);
        Save(ctx, "Crosshairs", std::to_string(v));
      }
    }
#ifdef SUPERMODEL_PS5_VULKAN
    // live: the motion sensor (L3 centres the aim) or the left stick, for the
    // guns and Star Wars Trilogy's flight stick
    if (guns || (ctx.game && PS5Gyro::MotionStick(ctx.game->name, ctx.game->parent)))
    {
      bool motion = PS5Gyro::Motion(ctx.iniPath);
      if (ValueRow("Aim with", motion ? "Motion (L3: centre)" : "Left stick"))
      {
        PS5Gyro::SetMotion(!motion);
        Save(ctx, "GunAim", motion ? "stick" : "motion");
      }
    }
#endif

    struct Volume { const char *label, *key; };
    static const Volume volumes[] = {
      { "Music volume", "MusicVolume" },
      { "Sound volume", "SoundVolume" },
    };
    for (auto &v : volumes)
    {
      if (!strcmp(v.key, "MusicVolume") && ctx.game && ctx.game->mpeg_board == Game::MPEG_BOARD_NONE)
        continue;
      int vol = cfg[v.key].ValueAs<int>();
      char text[16];
      snprintf(text, sizeof(text), "%d%%", vol);
      int d = ValueRow(v.label, text);
      if (d)
      {
        vol = std::max(0, std::min(200, vol + d * 10));
        cfg.Get(v.key).SetValue(vol);
        Save(ctx, v.key, std::to_string(vol));
      }
    }
  }

  // Temporary test switches, saved to Supermodel.ini and used from the next
  // game start (the renderers read them when a game starts). The rows show
  // the saved choice.
  std::map<std::string, int> s_debugChoice;

  void DebugRows(const PS5Menu::Context &ctx)
  {
    Util::Config::Node &cfg = *ctx.config;
    struct Debug { const char *label, *key; std::vector<const char *> names; int def; };
    static const Debug rows[] = {
      { "Batched draws", "BatchedDraws", { "Off", "Multi-draw", "Indirect" }, 1 },
      { "Quad rendering", "QuadRendering", { "Off", "On" }, 0 },
      { "2D upload buffer", "UploadBuffer2D", { "Off", "On" }, 1 },
      { "Multi-threaded", "MultiThreaded", { "Off", "On" }, 1 },
      { "GPU multi-threaded", "GPUMultiThreaded", { "Off", "On" }, 1 },
      { "Model 1 renderer", "Model1SoftwareRender", { "GPU", "CPU" }, 0 },
      { "Model 2 renderer", "Model2SoftwareRender", { "GPU", "CPU" }, 0 },
    };
    {
      // live: the 3D renderer reads it every frame (New3D.cpp)
      static const char *tests[] = { "Normal", "No scroll fog", "No ambient fog", "No fog layers",
                                     "No stencil test", "No depth test", "No spotlight",
                                     "No line of sight", "Skip off-screen views", "Clamp views to screen",
                                     "Depth clear: ClearBuffer", "Depth clear: full frame" };
      const int n = int(sizeof(tests) / sizeof(tests[0]));
      ImGui::Spacing();
      ImGui::TextDisabled("3D test (changes at once, not saved)");
      if (int d = ValueRow("3D test", tests[g_ps5Test3D]))
      {
        g_ps5Test3D = (g_ps5Test3D + d + n) % n;
        printf("[ps5-menu] 3D test: %s\n", tests[g_ps5Test3D]);
      }
    }
    ImGui::Spacing();
    ImGui::TextDisabled("Debug (used from the next game start)");
    for (auto &r : rows)
    {
      auto it = s_debugChoice.find(r.key);
      if (it == s_debugChoice.end())
      {
        const Util::Config::Node *n = cfg.TryGet(r.key);
        int v = r.def;
        if (n)
          v = r.names.size() == 2 ? int(n->ValueAs<bool>()) : n->ValueAs<int>();
        it = s_debugChoice.emplace(r.key, v).first;
      }
      int n = int(r.names.size());
      int v = std::max(0, std::min(n - 1, it->second));
      int d = ValueRow(r.label, r.names[v]);
      if (d)
      {
        v = (v + d + n) % n;
        it->second = v;
        Save(ctx, r.key, std::to_string(v));
        PS5Menu::SetStatus(std::string(r.label) + ": used from the next game start");
      }
    }
  }

  void DrawSettings(const PS5Menu::Context &ctx)
  {
    Heading("Settings");
    FocusHere(&s_focusFirst);
    SettingsRows(ctx);
    DebugRows(ctx);

    if (Row("Back") || BackPressed())
      SetPage(Page::Main);

    Status();
    ImGui::Spacing();
    ImGui::TextDisabled("Left/Right: change   Circle: back");
  }

  void DrawConfirmQuit()
  {
    Heading("Quit Supermodel?");
    ImGui::TextUnformatted("Settings and records (NVRAM) are saved.");
    ImGui::Spacing();
    FocusHere(&s_focusFirst);
    if (Row("No, go back") || BackPressed())
      SetPage(Page::Main);
    if (Row("Yes, quit"))
    {
      s_action = PS5Menu::Action::Quit;
      PS5Menu::Close();
    }
  }

  std::string Lower(std::string s)
  {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
  }
}

bool PS5Menu::Init(SDL_Window *window)
{
  if (s_ready)
    return true;
  s_window = window;

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NoMouseCursorChange;
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.ConfigNavCursorVisibleAlways = true;
  io.Fonts->AddFontDefaultVector();

  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  style.FontSizeBase = kFontSize;
  style.WindowPadding = ImVec2(28, 24);
  style.WindowRounding = 10.0f;
  style.FrameRounding = 6.0f;
  style.ItemSpacing = ImVec2(12, 6);
  style.WindowBorderSize = 0.0f;
  style.Colors[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.07f, 0.10f, 0.94f);
  style.Colors[ImGuiCol_Header] = ImVec4(0.20f, 0.36f, 0.62f, 0.55f);
  style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.24f, 0.44f, 0.78f, 0.80f);
  style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.28f, 0.50f, 0.88f, 1.00f);
  style.Colors[ImGuiCol_NavCursor] = ImVec4(1.0f, 0.80f, 0.25f, 1.0f);
  style.ScrollbarSize = 18.0f;
  style.SelectableTextAlign = ImVec2(0.0f, 0.5f);

  PS5Crumb("menu: ImGui SDL2 backend");
  if (!PlatformInit(window))
  {
    printf("[ps5-menu] ImGui SDL2 backend init failed\n");
    ImGui::DestroyContext();
    return false;
  }
  PS5Crumb("menu: ImGui renderer backend");
  if (!RendererInit())
  {
    printf("[ps5-menu] ImGui backend init failed\n");
    ImGui::DestroyContext();
    return false;
  }
  ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_AutoAll);
  SDL_AddEventWatch(EventWatch, nullptr);
  s_ready = true;
  PS5Crumb("menu: ready");
  printf("[ps5-menu] ready\n");
  return true;
}

void PS5Menu::Shutdown()
{
  if (!s_ready)
    return;
  SDL_DelEventWatch(EventWatch, nullptr);
  s_ready = false;
  if (s_logoTex)
    FreeTexture(s_logoTex);
  s_logoTex = 0;
  RendererShutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
}

namespace
{
  // ---- ROM picker helpers ----------------------------------------------

  struct PickEntry
  {
    std::string file;       // zip file name
    std::string base;       // file name without .zip, lower case
    std::string parent;     // parent set's name (for clones), or ""
    std::string title, info;
    bool nfs = false;       // on the NFS share (copied to the PS5 when chosen)
    std::string nfsPath;    // its path on the share
  };

  struct MediaDir
  {
    bool nfs = false;
    std::string path;       // a folder of images named after the ROM sets
    int priority = 0;
  };

  struct Art
  {
    ImTextureID tex = 0;
    int w = 0, h = 0;
    uint32_t used = 0;
  };

  bool IsDir(const std::string &path)
  {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
  }

  bool LocalSize(const std::string &path, uint64_t *size)
  {
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
      return false;
    *size = uint64_t(st.st_size);
    return true;
  }

  std::vector<std::string> LocalList(const std::string &dir, bool dirs)
  {
    std::vector<std::string> names;
    if (DIR *d = opendir(dir.c_str()))
    {
      while (dirent *e = readdir(d))
      {
        std::string name = e->d_name;
        if (name.empty() || name == "." || name == "..")
          continue;
        if (IsDir(dir + "/" + name) == dirs)
          names.push_back(name);
      }
      closedir(d);
    }
    return names;
  }

  bool ReadLocal(const std::string &path, std::vector<uint8_t> *data)
  {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
      return false;
    data->clear();
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
      data->insert(data->end(), buf, buf + n);
    fclose(f);
    return !data->empty();
  }

  // Skraper's media folders, best for a game list first; others come last
  int MediaPriority(const std::string &folder)
  {
    static const char *order[] = {
      "mixrbv2", "mixrbv1", "mix", "images", "image", "screenshot", "screenshots", "snap", "snaps", "ss",
      "box2dfront", "box-2d", "boxart", "box3d", "box-3d", "titles", "title", "titlescreens", "fanart",
      "wheel", "marquee", "marquees", "logos",
    };
    std::string f = Lower(folder);
    if (f == "videos" || f == "video" || f == "manuals" || f == "manual" || f == "maps")
      return -1;   // not images
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++)
      if (f == order[i])
        return int(i);
    return 100;
  }

  void AddMediaRoot(std::vector<MediaDir> *dirs, bool nfs, const std::string &root)
  {
    std::vector<std::string> subs;
    if (nfs)
    {
      std::vector<PS5Nfs::Entry> list;
      if (!PS5Nfs::List(root, &list))
        return;
      for (auto &e : list)
        if (e.dir)
          subs.push_back(e.name);
    }
    else
    {
      if (!IsDir(root))
        return;
      subs = LocalList(root, true);
    }
    // images directly in media/ too
    dirs->push_back({ nfs, root, 50 });
    for (auto &s : subs)
    {
      int p = MediaPriority(s);
      if (p >= 0)
        dirs->push_back({ nfs, root + "/" + s, p });
    }
    printf("[ps5-menu] media: %s%s (%zu folders)\n", nfs ? "NFS " : "", root.c_str(), subs.size());
  }

  // A full-screen status line (and progress bar when fraction >= 0)
  void StatusScreen(const std::string &title, const std::string &line, float fraction)
  {
    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    ClearScreen(w, h);
    SDL_PumpEvents();
    BeginFrame();
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(1100.0f, 0), ImGuiCond_Always);
    ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav);
    Heading(title.c_str());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(line.c_str());
    ImGui::PopTextWrapPos();
    if (fraction >= 0.0f)
    {
      ImGui::Spacing();
      ImGui::ProgressBar(fraction, ImVec2(-1, kFontSize * 1.2f));
      ImGui::TextDisabled("Circle: cancel");
    }
    ImGui::End();
    EndFrame();
    SwapScreen();
  }

  // Finds the folder on the share with the most ROM sets named in Games.xml
  // (the share's own folder and up to three levels below it). A folder named
  // preferLeaf (or, without one, with "supermodel" in its name) that has any
  // wins.
  std::string FindNfsRomFolder(const std::map<std::string, Game> &games, const std::string &preferLeaf = std::string())
  {
    struct Item { std::string path; int depth; };
    std::vector<Item> queue = { { "", 0 } };
    std::string best, named;
    int bestCount = 0, namedCount = 0, visited = 0;
    for (size_t qi = 0; qi < queue.size() && visited < 400; qi++)
    {
      Item it = queue[qi];
      visited++;
      if ((visited % 10) == 1)
        StatusScreen("Looking for ROM sets on the NFS share", PS5Nfs::Describe() + "/" + it.path, -1.0f);
      std::vector<PS5Nfs::Entry> list;
      if (!PS5Nfs::List(it.path, &list))
        continue;
      int count = 0;
      for (auto &e : list)
      {
        std::string n = Lower(e.name);
        if (!e.dir && n.size() > 4 && n.compare(n.size() - 4, 4, ".zip") == 0 && games.count(n.substr(0, n.size() - 4)))
          count++;
        if (e.dir && it.depth < 3 && !e.name.empty() && e.name[0] != '.' && e.name[0] != '@' && e.name[0] != '#' &&
            e.name[0] != '$' && n != "media" && n != "videos" && n != "images" && n != "snap")
          queue.push_back({ it.path.empty() ? e.name : it.path + "/" + e.name, it.depth + 1 });
      }
      if (count > bestCount)
      {
        bestCount = count;
        best = it.path;
      }
      // a folder named for Supermodel wins over a bigger one (a MAME folder
      // holds the same sets, and thousands of others)
      std::string leaf = Lower(it.path.substr(it.path.find_last_of('/') + 1));
      bool wanted = preferLeaf.empty() ? leaf.find("supermodel") != std::string::npos : leaf == Lower(preferLeaf);
      if (count > namedCount && wanted)
      {
        namedCount = count;
        named = it.path;
      }
    }
    if (namedCount)
    {
      best = named;
      bestCount = namedCount;
    }
    printf("[ps5-nfs] searched %d folders: best \"%s\" with %d ROM sets\n", visited, best.c_str(), bestCount);
    fflush(stdout);
    return bestCount ? best : std::string("\x01");   // \x01: none found
  }

  // "/Games/Supermodel/" -> "Games/Supermodel": NFS ROM folders are relative
  // to the share
  std::string TrimSlashes(std::string s)
  {
    while (!s.empty() && (s.front() == '/' || s.front() == ' '))
      s.erase(s.begin());
    while (!s.empty() && (s.back() == '/' || s.back() == ' '))
      s.pop_back();
    return s;
  }

  int CountRomSets(const std::vector<PS5Nfs::Entry> &list, const std::map<std::string, Game> &games)
  {
    int count = 0;
    for (auto &e : list)
    {
      std::string n = Lower(e.name);
      if (!e.dir && n.size() > 4 && n.compare(n.size() - 4, 4, ".zip") == 0 && games.count(n.substr(0, n.size() - 4)))
        count++;
    }
    return count;
  }

  // Folder browser for the NFS ROM folder (blocking). Starts in *folder
  // (or the share's top folder). Returns 1 with *folder set when a folder is
  // chosen, 2 for "search the share", 3 for "type a path", 0 to cancel.
  int BrowseNfsFolder(const std::string &nfsURL, const std::map<std::string, Game> &games, std::string *folder)
  {
    StatusScreen("Connecting to the NFS share", nfsURL, -1.0f);
    std::string err;
    if (!PS5Nfs::Connect(nfsURL, &err))
    {
      PS5Menu::Ask("NFS share not available", nfsURL + "\n\n" + err, { "OK" });
      return 0;
    }

    std::string path = TrimSlashes(*folder);
    std::vector<std::string> dirs;
    int sets = 0;
    bool reload = true;
    int focusPending = 3;
    int result = -1;
    std::string selectPath;   // "" or a folder chosen this frame
    StartInput();
    while (result < 0)
    {
      if (reload)
      {
        reload = false;
        std::vector<PS5Nfs::Entry> list;
        if (!PS5Nfs::List(path, &list) && !path.empty())
        {
          path.clear();   // gone: start at the top
          PS5Nfs::List(path, &list);
        }
        dirs.clear();
        for (auto &e : list)
          if (e.dir && !e.name.empty() && e.name[0] != '.' && e.name[0] != '@' && e.name[0] != '#' && e.name[0] != '$')
            dirs.push_back(e.name);
        std::sort(dirs.begin(), dirs.end(), [](const std::string &a, const std::string &b) { return Lower(a) < Lower(b); });
        sets = CountRomSets(list, games);
        focusPending = 3;
        StartInput();
      }

      SDL_Event ev;
      while (SDL_PollEvent(&ev))
      {
        if (ev.type == SDL_QUIT)
          result = 0;
      }
      int w = 0, h = 0;
      SDL_GetWindowSize(s_window, &w, &h);
      ClearScreen(w, h);

      BeginFrame();
      ImGuiIO &io = ImGui::GetIO();
      ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
      ImGui::SetNextWindowSize(ImVec2(std::min(1400.0f, io.DisplaySize.x - 80), io.DisplaySize.y - 120), ImGuiCond_Always);
      if (focusPending > 0)
        ImGui::SetNextWindowFocus();
      ImGui::Begin("##nfsbrowse", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                               ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | GateFlags());
      Heading("Choose the NFS ROM folder");
      ImGui::TextUnformatted((PS5Nfs::Describe() + "/" + path).c_str());
      if (sets)
        ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.5f, 1.0f), "%d Supermodel ROM sets in this folder", sets);
      else
        ImGui::TextDisabled("No Supermodel ROM sets in this folder");
      ImGui::Spacing();

      float footer = ImGui::GetFrameHeightWithSpacing() * 1.2f;
      ImGui::BeginChild("##dirs", ImVec2(0, -footer), ImGuiChildFlags_NavFlattened, GateFlags());
      FocusHere(&focusPending);
      std::string label = "Use this folder" + std::string(sets ? " (" + std::to_string(sets) + " ROM sets)" : "");
      if (Row(label.c_str()))
      {
        *folder = path;
        result = 1;
      }
      if (!path.empty() && Row(".. (up a folder)"))
        selectPath = path.find('/') == std::string::npos ? std::string("\x01") : path.substr(0, path.find_last_of('/'));
      for (size_t i = 0; i < dirs.size(); i++)
      {
        ImGui::PushID(int(i));
        std::string d = "[" + dirs[i] + "]";
        if (Row(d.c_str()))
          selectPath = path.empty() ? dirs[i] : path + "/" + dirs[i];
        ImGui::PopID();
      }
      ImGui::Spacing();
      if (Row("Search the share for ROM sets"))
        result = 2;
      if (Row("Type a path"))
        result = 3;
      if (Row("Cancel"))
        result = 0;
      ImGui::EndChild();
      if (BackPressed())
      {
        if (path.empty())
          result = 0;
        else
          selectPath = path.find('/') == std::string::npos ? std::string("\x01") : path.substr(0, path.find_last_of('/'));
      }
      ImGui::TextDisabled("Cross: open folder   Circle: up a folder");
      ImGui::End();
      EndFrame();
      SwapScreen();

      if (!selectPath.empty() && result < 0)
      {
        path = selectPath == "\x01" ? std::string() : selectPath;
        selectPath.clear();
        reload = true;
      }
    }
    s_takeInput = false;
    printf("[ps5-nfs] folder browser: %s \"%s\"\n", result == 1 ? "chose" : result == 2 ? "search" : result == 3 ? "type" : "cancel", folder->c_str());
    fflush(stdout);
    return result;
  }

  // The NFS ROM folder row's action: browse (or type) and save. True when
  // the setting changed.
  bool ChooseNfsFolder(const PS5Menu::Sources &src, const std::string &nfsURL, const std::map<std::string, Game> &games, std::string *setting)
  {
    std::string folder = *setting;
    int r = BrowseNfsFolder(nfsURL, games, &folder);
    if (r == 0)
      return false;
    if (r == 2)
      folder.clear();
    if (r == 3 && !PS5Menu::EditText("NFS ROM folder", "The folder under the share that holds the zips, e.g. Games/Supermodel. Clear it to search the share.", &folder))
      return false;
    folder = TrimSlashes(folder);
    if (folder == *setting)
      return false;
    *setting = folder;
    PS5Ini::SetGlobal(src.iniPath, { { "NFSROMFolder", "\"" + folder + "\"" } });
    remove((src.configDir + "nfs-rom-folder-v2.txt").c_str());
    return true;
  }

  // Copies a ROM set (and its parent) from the share into the ROMs folder.
  bool CopyFromNfs(const PickEntry &e, const std::string &nfsFolder, const std::string &romDir, std::string *error)
  {
    std::vector<std::pair<std::string, std::string>> files = { { e.nfsPath, e.file } };
    if (!e.parent.empty())
    {
      uint64_t sz;
      std::string pfile = e.parent + ".zip";
      if (!LocalSize(romDir + "/" + pfile, &sz))
        files.push_back({ (nfsFolder.empty() ? pfile : nfsFolder + "/" + pfile), pfile });
    }
    for (auto &f : files)
    {
      uint64_t remote = 0, local = 0;
      if (!PS5Nfs::Size(f.first, &remote))
      {
        if (&f == &files[0])
        {
          *error = "not found on the share: " + f.first;
          return false;
        }
        continue;   // the parent isn't on the share: the game may not need it
      }
      if (LocalSize(romDir + "/" + f.second, &local) && local == remote)
        continue;   // copied before
      uint32_t lastDraw = 0;
      bool ok = PS5Nfs::CopyTo(f.first, romDir + "/" + f.second, [&](uint64_t done, uint64_t total) {
        if (AnyControllerButton(SDL_CONTROLLER_BUTTON_B))
          return false;
        uint32_t now = SDL_GetTicks();
        if (now - lastDraw >= 50)
        {
          lastDraw = now;
          char line[256];
          snprintf(line, sizeof(line), "%s: %.1f of %.1f MB", f.second.c_str(), double(done) / 1048576.0, double(total) / 1048576.0);
          StatusScreen("Copying from the NFS share", line, total ? float(double(done) / double(total)) : 0.0f);
        }
        return true;
      }, error);
      if (!ok)
        return false;
    }
    return true;
  }
}

// The share's ROM folder as the game list last found it: the setting, else
// the folder the list searched for (nfs-rom-folder-v2.txt). "" for none.
static std::string KnownNfsFolder(const PS5Menu::Sources &src)
{
  std::string folder = TrimSlashes(src.nfsFolder);
  if (folder.empty())
  {
    std::vector<uint8_t> cached;
    if (ReadLocal(src.configDir + "nfs-rom-folder-v2.txt", &cached))
    {
      folder.assign(cached.begin(), cached.end());
      while (!folder.empty() && (folder.back() == '\n' || folder.back() == '\r'))
        folder.pop_back();
      if (folder == "/")
        folder.clear();
    }
  }
  return folder;
}

// The address offered when a share is first typed in (none is set by default): the example address, as the
// shelf's (StubStation's settings_screen.c)
static const char *const kNfsShareSuggestion = "nfs://192.168.1.85/";

std::string PS5Menu::NfsRomFolderURL(const Sources &src)
{
  if (src.source != "nfs" && src.source != "both")
    return std::string();
  std::string url = src.nfsURL;
  while (!url.empty() && url.back() == '/')
    url.pop_back();
  if (url.empty() || url == "nfs:")
    return std::string();
  std::string folder = KnownNfsFolder(src);
  return folder.empty() ? url : url + "/" + folder;
}

bool PS5Menu::ShowProgress(const std::string &title, const std::string &line, float fraction)
{
  if (!s_ready)
    return true;
  StatusScreen(title, line, fraction);
  return !AnyControllerButton(SDL_CONTROLLER_BUTTON_B);
}

bool PS5Menu::EditText(const std::string &title, const std::string &hint, std::string *text)
{
  if (!s_ready)
    return false;
  static const char *rowsLower[] = { "1234567890", "qwertyuiop", "asdfghjkl:", "zxcvbnm./-", "_@~" };
  static const char *rowsUpper[] = { "!*$%&'()=+", "QWERTYUIOP", "ASDFGHJKL;", "ZXCVBNM,?\\", "_@~" };
  std::string value = *text;
  bool shift = false;
  int focusPending = 3;
  int result = 0;   // 1 done, -1 cancelled
  StartInput();
  while (!result)
  {
    SDL_Event e;
    while (SDL_PollEvent(&e))
    {
      if (e.type == SDL_QUIT)
        result = -1;
    }
    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    ClearScreen(w, h);

    BeginFrame();
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(1300.0f, 0), ImGuiCond_Always);
    if (focusPending > 0)
      ImGui::SetNextWindowFocus();
    ImGui::Begin("##osk", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | GateFlags());
    Heading(title.c_str());
    if (!hint.empty())
    {
      ImGui::PushTextWrapPos(0.0f);
      ImGui::TextDisabled("%s", hint.c_str());
      ImGui::PopTextWrapPos();
    }
    // the text, with a cursor at the end
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.5f));
    ImGui::BeginChild("##value", ImVec2(0, kFontSize * 1.8f), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
    ImGui::SetCursorPos(ImVec2(10, kFontSize * 0.35f));
    ImGui::Text("%s%s", value.c_str(), (SDL_GetTicks() / 500) % 2 ? "_" : " ");
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Spacing();

    const float key = kFontSize * 1.9f;
    const char **rows = shift ? rowsUpper : rowsLower;
    for (int r = 0; r < 5; r++)
    {
      for (const char *c = rows[r]; *c; c++)
      {
        char label[8];
        snprintf(label, sizeof(label), "%c##k%d%d", *c, r, int(c - rows[r]));
        if (c != rows[r])
          ImGui::SameLine();
        if (r == 1 && c == rows[r])
          FocusHere(&focusPending);
        if (KeyButton(label, ImVec2(key, key)))
          value += *c;
      }
      if (r == 4)
      {
        ImGui::SameLine();
        if (KeyButton("Space", ImVec2(key * 2 + 8, key)))
          value += ' ';
        ImGui::SameLine();
        if (KeyButton(shift ? "abc" : "ABC", ImVec2(key * 2 + 8, key)))
          shift = !shift;
        ImGui::SameLine();
        if (KeyButton("Delete", ImVec2(key * 2 + 8, key)) && !value.empty())
          value.pop_back();
        ImGui::SameLine();
        if (KeyButton("Clear", ImVec2(key * 2 + 8, key)))
          value.clear();
      }
    }
    ImGui::Spacing();
    if (KeyButton("Done", ImVec2(key * 4, key)))
      result = 1;
    ImGui::SameLine();
    if (KeyButton("Cancel", ImVec2(key * 4, key)))
      result = -1;
    ImGui::TextDisabled("Square: delete   Triangle: capitals   Options: done   Circle: cancel");

    if (!s_gate)
    {
      if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace))
      {
        if (!value.empty())
          value.pop_back();
      }
      if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false))
        shift = !shift;
      if (ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) || ImGui::IsKeyPressed(ImGuiKey_F2, false))
        result = 1;
      if (BackPressed())
        result = -1;
      // a keyboard works too
      for (int i = 0; i < io.InputQueueCharacters.Size; i++)
        if (io.InputQueueCharacters[i] >= 32 && io.InputQueueCharacters[i] < 127)
          value += char(io.InputQueueCharacters[i]);
    }
    ImGui::End();
    EndFrame();
    SwapScreen();
  }
  s_takeInput = false;
  if (result == 1)
    *text = value;
  printf("[ps5-menu] \"%s\": %s\n", title.c_str(), result == 1 ? value.c_str() : "(cancelled)");
  fflush(stdout);
  return result == 1;
}

std::string PS5Menu::PickROM(const Sources &src, const std::map<std::string, Game> &games,
                             const std::string &lastROM, const std::string &errorIn, bool *back)
{
  if (back)
    *back = false;
  if (!s_ready)
    return std::string();

  const std::string &romDir = src.romDir;
  std::string error = errorIn;
  std::string source = src.source, nfsURL = src.nfsURL, nfsFolderSetting = TrimSlashes(src.nfsFolder);

  // First start: where are the ROMs?
  if (source != "local" && source != "nfs" && source != "both")
  {
    int c = Ask("Where are your ROM sets?",
                "Choose where the game list comes from. You can change this, and the NFS share's address, "
                "in Options on the main menu or at the bottom of the game list.\n\nOn the PS5: zips in " + romDir + ".\n"
                "On an NFS share: a network folder (NFSv3); a chosen game is copied to the PS5 first.",
                { "On the PS5", "On an NFS share", "Both" });
    if (c < 0)
      return std::string();
    source = c == 0 ? "local" : c == 1 ? "nfs" : "both";
    PS5Ini::SetGlobal(src.iniPath, { { "ROMSource", source } });
    if (source != "local")
    {
      std::string url = nfsURL.empty() ? std::string(kNfsShareSuggestion) : nfsURL;
      if (EditText("NFS share", "nfs://server/export/folder/  (for a Synology: nfs://<NAS address>/volume1/<shared folder>/)", &url))
      {
        nfsURL = url;
        PS5Ini::SetGlobal(src.iniPath, { { "NFSShare", "\"" + nfsURL + "\"" } });
      }
    }
  }
  const bool useLocal = source != "nfs";
  auto useNfs = [&]() { return source != "local" && !nfsURL.empty() && nfsURL != "nfs://"; };
  std::vector<PickEntry> entries;
  std::vector<MediaDir> mediaDirs;
  std::string nfsFolder, nfsStatus;
  int focus = 0;

  auto makeEntry = [&](const std::string &name, bool nfs) {
    PickEntry en;
    en.file = name;
    en.nfs = nfs;
    en.base = Lower(name.substr(0, name.size() - 4));
    auto it = games.find(en.base);
    if (it != games.end())
    {
      const Game &g = it->second;
      en.parent = g.parent;
      en.title = g.title;
      if (!g.version.empty())
        en.title += " (" + g.version + ")";
      if (g.year)
        en.info = std::to_string(g.year) + "  ";
      static const char *platforms[] = { "Model 3", "PRO-1000", "Model 1", "Model 2", "System 32" };
      int pf = int(g.platform);
      en.info += g.manufacturer + "   " + (pf >= 0 && pf < 5 ? platforms[pf] : "") + "   " + name;
    }
    else
    {
      en.title = name.substr(0, name.size() - 4);
      en.info = name + "  (not in Games.xml)";
    }
    if (nfs)
    {
      en.nfsPath = nfsFolder.empty() ? name : nfsFolder + "/" + name;
      en.info += "   [NFS]";
    }
    return en;
  };

  auto scan = [&]()
  {
    entries.clear();
    mediaDirs.clear();
    nfsStatus.clear();

    // Local ROMs: the directory listing, and a check for <name>.zip of every
    // game in Games.xml (the PS5's directory listing has returned nothing for
    // a folder that holds zips).
    std::vector<std::string> files;
    for (auto &name : useLocal ? LocalList(romDir, false) : std::vector<std::string>())
      if (name.size() >= 5 && Lower(name.substr(name.size() - 4)) == ".zip")
        files.push_back(name);
    size_t listed = files.size();
    for (auto &g : games)
    {
      if (!useLocal)
        break;
      for (const std::string &name : { g.first + ".zip", g.first + ".ZIP" })
      {
        uint64_t sz;
        if (LocalSize(romDir + "/" + name, &sz) &&
            std::find_if(files.begin(), files.end(), [&](const std::string &f) { return Lower(f) == Lower(name); }) == files.end())
          files.push_back(name);
      }
    }
    printf("[ps5-menu] %s: %zu zips listed, %zu more found by name\n", romDir.c_str(), listed, files.size() - listed);
    for (auto &name : files)
      entries.push_back(makeEntry(name, false));

    // NFS share
    if (useNfs())
    {
      StatusScreen("Connecting to the NFS share", nfsURL, -1.0f);
      std::string err;
      if (!PS5Nfs::Connect(nfsURL, &err))
        nfsStatus = "NFS share not available: " + err;
      else
      {
        nfsFolder = nfsFolderSetting;
        const std::string cacheFile = src.configDir + "nfs-rom-folder-v2.txt";   // v2: searched preferring a Supermodel folder
        if (nfsFolder.empty())
        {
          std::vector<uint8_t> cached;
          if (ReadLocal(cacheFile, &cached))
          {
            nfsFolder.assign(cached.begin(), cached.end());
            while (!nfsFolder.empty() && (nfsFolder.back() == '\n' || nfsFolder.back() == '\r'))
              nfsFolder.pop_back();
            if (nfsFolder == "/")
              nfsFolder.clear();
          }
          std::vector<PS5Nfs::Entry> probe;
          if (cached.empty() || !PS5Nfs::List(nfsFolder, &probe))
          {
            nfsFolder = FindNfsRomFolder(games);
            if (nfsFolder != "\x01")
            {
              if (FILE *f = fopen(cacheFile.c_str(), "w"))
              {
                fprintf(f, "%s\n", nfsFolder.empty() ? "/" : nfsFolder.c_str());
                fclose(f);
              }
            }
          }
        }
        if (nfsFolder == "\x01")
        {
          nfsFolder.clear();
          nfsStatus = "No ROM sets found on " + PS5Nfs::Describe() + ". Choose \"NFS ROM folder\" below to pick the folder.";
        }
        else
        {
          std::vector<PS5Nfs::Entry> list;
          bool found = PS5Nfs::List(nfsFolder, &list);
          if (!found && !nfsFolder.empty())
          {
            // e.g. "Supermodel" for Games/Supermodel: look for a folder of that name
            std::string leaf = nfsFolder.substr(nfsFolder.find_last_of('/') + 1);
            std::string where = FindNfsRomFolder(games, leaf);
            std::string whereLeaf = where.substr(where.find_last_of('/') + 1);
            if (where != "\x01" && Lower(whereLeaf) == Lower(leaf) && PS5Nfs::List(where, &list))
            {
              printf("[ps5-nfs] NFS ROM folder \"%s\" is at \"%s\"\n", nfsFolder.c_str(), where.c_str());
              nfsFolder = nfsFolderSetting = where;
              PS5Ini::SetGlobal(src.iniPath, { { "NFSROMFolder", "\"" + where + "\"" } });
              found = true;
            }
          }
          if (!found)
            nfsStatus = "NFS ROM folder \"" + nfsFolder + "\" not found on " + PS5Nfs::Describe() +
                        ". Choose \"NFS ROM folder\" below to pick it from the share's folders.";
          size_t added = 0;
          for (auto &e : list)
          {
            std::string n = Lower(e.name);
            if (e.dir || n.size() < 5 || n.compare(n.size() - 4, 4, ".zip") != 0)
              continue;
            bool local = std::find_if(files.begin(), files.end(), [&](const std::string &f) { return Lower(f) == n; }) != files.end();
            if (local)
              continue;
            // a whole MAME folder holds thousands of zips: only the ones Supermodel runs
            if (!games.count(n.substr(0, n.size() - 4)))
              continue;
            entries.push_back(makeEntry(e.name, true));
            added++;
          }
          if (nfsStatus.empty() && !added && !CountRomSets(list, games))
            nfsStatus = "No Supermodel ROM sets in " + PS5Nfs::Describe() + "/" + nfsFolder +
                        ". Choose \"NFS ROM folder\" below to pick another folder.";
          printf("[ps5-nfs] %s/%s: %zu ROM sets\n", PS5Nfs::Describe().c_str(), nfsFolder.c_str(), added);
          AddMediaRoot(&mediaDirs, true, nfsFolder.empty() ? std::string("media") : nfsFolder + "/media");
        }
      }
    }

    // Skraper art: media/ next to the ROMs, or in the data folder
    AddMediaRoot(&mediaDirs, false, romDir + "/media");
    std::string root = romDir.substr(0, romDir.find_last_of('/'));
    if (root != romDir)
      AddMediaRoot(&mediaDirs, false, root + "/media");
    std::stable_sort(mediaDirs.begin(), mediaDirs.end(), [](const MediaDir &a, const MediaDir &b) { return a.priority < b.priority; });

    std::sort(entries.begin(), entries.end(), [](const PickEntry &a, const PickEntry &b) { return Lower(a.title) < Lower(b.title); });
    focus = 0;
    for (size_t i = 0; i < entries.size(); i++)
      if (entries[i].file == lastROM)
        focus = int(i);
    printf("[ps5-menu] ROM picker: %zu ROM sets\n", entries.size());
    fflush(stdout);
  };

  // Art for the game under the cursor, loaded once the cursor rests on it
  std::map<std::string, Art> arts;
  uint32_t artClock = 0;
  auto loadArt = [&](const PickEntry &e) -> Art *
  {
    auto it = arts.find(e.base);
    if (it != arts.end())
    {
      it->second.used = ++artClock;
      return it->second.tex ? &it->second : nullptr;
    }
    // keep a few dozen
    if (arts.size() >= 32)
    {
      auto oldest = arts.begin();
      for (auto a = arts.begin(); a != arts.end(); ++a)
        if (a->second.used < oldest->second.used)
          oldest = a;
      if (oldest->second.tex)
        FreeTexture(oldest->second.tex);
      arts.erase(oldest);
    }
    Art &art = arts[e.base];
    art.used = ++artClock;
    std::vector<uint8_t> data;
    std::string found;
    for (const std::string &name : { e.base, e.parent })
    {
      if (name.empty() || !found.empty())
        continue;
      for (auto &d : mediaDirs)
      {
        for (const char *ext : { ".png", ".jpg", ".PNG", ".jpeg", ".JPG" })
        {
          std::string path = d.path + "/" + name + ext;
          bool ok = d.nfs ? PS5Nfs::ReadAll(path, &data, 16u << 20) : ReadLocal(path, &data);
          if (ok && !data.empty())
          {
            found = (d.nfs ? "nfs:" : "") + path;
            break;
          }
        }
        if (!found.empty())
          break;
      }
    }
    if (found.empty())
      return nullptr;
    int w = 0, h = 0, comp = 0;
    unsigned char *pixels = stbi_load_from_memory(data.data(), int(data.size()), &w, &h, &comp, 4);
    if (!pixels)
    {
      printf("[ps5-menu] art %s: not a PNG/JPEG it can read\n", found.c_str());
      return nullptr;
    }
    art.tex = MakeTexture(pixels, w, h);
    stbi_image_free(pixels);
    art.w = w;
    art.h = h;
    printf("[ps5-menu] art %s (%dx%d)\n", found.c_str(), w, h);
    fflush(stdout);
    return &art;
  };

  scan();

  int focusPending = 3;
  bool rescan = false;
  int cursor = -1, cursorShown = -1;
  int copyIndex = -1;
  bool editShare = false, editFolder = false;
  uint32_t cursorSince = 0;
  Art *shownArt = nullptr;
  StartInput();

  std::string chosen;
  bool quit = false, goBack = false;
  while (chosen.empty() && !quit && !goBack)
  {
    SDL_Event ev;
    while (SDL_PollEvent(&ev))   // ImGui gets them through the event watch
    {
      if (ev.type == SDL_QUIT)
        quit = true;
    }

    // art: once the cursor has rested on a game for a moment
    if (cursor != cursorShown && cursor >= 0 && cursor < int(entries.size()) && SDL_GetTicks() - cursorSince > 150)
    {
      cursorShown = cursor;
      shownArt = mediaDirs.empty() ? nullptr : loadArt(entries[cursor]);
    }

    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    ClearScreen(w, h);

    BeginFrame();
    ImGuiIO &io = ImGui::GetIO();
    const bool artPanel = !mediaDirs.empty();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(artPanel ? 1800.0f : 1400.0f, io.DisplaySize.x - 80), io.DisplaySize.y - 120), ImGuiCond_Always);
    if (focusPending > 0)
      ImGui::SetNextWindowFocus();   // only while placing the cursor: it would move the cursor out of the list
    ImGui::Begin("##picker", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | GateFlags());
    ImGui::PushFont(nullptr, kFontSize * 1.4f);
    ImGui::TextUnformatted("Supermodel");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextDisabled("  %s   Choose a game", SupermodelVersion().c_str());
    ImGui::Separator();
    if (!error.empty())
      ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f), "%s", error.c_str());
    if (!nfsStatus.empty())
      ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", nfsStatus.c_str());

    float footer = ImGui::GetFrameHeightWithSpacing() * 1.2f;
    float listW = artPanel ? ImGui::GetContentRegionAvail().x * 0.56f : 0.0f;
    ImGui::BeginChild("##list", ImVec2(listW, -footer), ImGuiChildFlags_NavFlattened, GateFlags());
    if (entries.empty())
    {
      ImGui::Spacing();
      ImGui::TextWrapped("No ROM sets found. Copy your own ROM zips (for example scud.zip) to %s over FTP%s, then choose Refresh.",
                         romDir.c_str(), useNfs() ? ", or put them on the NFS share" : "");
      ImGui::Spacing();
      FocusHere(&focusPending);
    }
    for (size_t i = 0; i < entries.size(); i++)
    {
      ImGui::PushID(int(i));
      bool focusThis = focusPending > 0 && int(i) == focus;
      if (focusThis)
        FocusHere(&focusPending);
      float rowH = kFontSize * 2.3f;
      bool activated = ImGui::Selectable("##game", false, 0, ImVec2(0, rowH));
      if (focusThis)
        ImGui::SetScrollHereY(0.5f);
      if (ImGui::IsItemFocused() && cursor != int(i))
      {
        cursor = int(i);
        cursorSince = SDL_GetTicks();
      }
      ImVec2 min = ImGui::GetItemRectMin();
      ImDrawList *dl = ImGui::GetWindowDrawList();
      dl->AddText(ImVec2(min.x + 10, min.y + 4), ImGui::GetColorU32(ImGuiCol_Text), entries[i].title.c_str());
      dl->AddText(nullptr, kFontSize * 0.7f, ImVec2(min.x + 10, min.y + kFontSize + 8), ImGui::GetColorU32(ImGuiCol_TextDisabled), entries[i].info.c_str());
      if (activated)
      {
        if (entries[i].nfs)
          copyIndex = int(i);   // copied after this frame (the copy draws its own frames)
        else
          chosen = romDir + "/" + entries[i].file;
      }
      ImGui::PopID();
    }
    ImGui::Spacing();
    if (Row("Refresh"))
      rescan = true;   // after this frame is finished
    {
      const char *names[] = { "PS5 and NFS share", "PS5 only", "NFS share only" };
      const char *keys[] = { "both", "local", "nfs" };
      int cur = source == "local" ? 1 : source == "nfs" ? 2 : 0;
      int d = ValueRow("Games from", names[cur]);
      if (d)
      {
        source = keys[(cur + d + 3) % 3];
        PS5Ini::SetGlobal(src.iniPath, { { "ROMSource", source } });
        rescan = true;
      }
    }
    if (source != "local")
    {
      std::string shown = nfsURL.empty() ? std::string("(not set)") : nfsURL;
      if (ValueRow("NFS share", shown.c_str()))
        editShare = true;
      if (ValueRow("NFS ROM folder", nfsFolderSetting.empty() ? "(search)" : nfsFolderSetting.c_str()))
        editFolder = true;
    }
    if (back)
    {
      if (Row("Main menu"))
        goBack = true;
    }
    else if (Row("Quit Supermodel"))
      quit = true;
    ImGui::EndChild();
    if (back && BackPressed())
      goBack = true;

    if (artPanel)
    {
      ImGui::SameLine();
      ImGui::BeginChild("##art", ImVec2(0, -footer), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
      ImVec2 avail = ImGui::GetContentRegionAvail();
      if (shownArt && cursorShown == cursor && shownArt->tex)
      {
        float s = std::min(avail.x / float(shownArt->w), avail.y / float(shownArt->h));
        ImVec2 size(float(shownArt->w) * s, float(shownArt->h) * s);
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - size.x) * 0.5f, ImGui::GetCursorPosY() + (avail.y - size.y) * 0.5f));
        ImGui::Image(ImTextureRef(shownArt->tex), size);
      }
      ImGui::EndChild();
    }

    ImGui::TextDisabled(back ? "Cross: play   Circle: main menu   Hold L3+R3 in game: menu"
                             : "Cross: play   Hold L3+R3 in game: menu");
    ImGui::End();
    EndFrame();
    SwapScreen();
    if (copyIndex >= 0)
    {
      std::string err;
      if (CopyFromNfs(entries[copyIndex], nfsFolder, romDir, &err))
        chosen = romDir + "/" + entries[copyIndex].file;
      else
        error = "Copy from the NFS share failed: " + err;
      copyIndex = -1;
    }
    if (editShare)
    {
      editShare = false;
      std::string url = nfsURL.empty() ? std::string(kNfsShareSuggestion) : nfsURL;
      if (EditText("NFS share", "nfs://server/export/folder/  (for a Synology: nfs://<NAS address>/volume1/<shared folder>/)", &url) && url != nfsURL)
      {
        nfsURL = url;
        PS5Ini::SetGlobal(src.iniPath, { { "NFSShare", "\"" + nfsURL + "\"" } });
        remove((src.configDir + "nfs-rom-folder-v2.txt").c_str());   // search the new share
        rescan = true;
      }
      StartInput();
      focusPending = 3;
    }
    if (editFolder)
    {
      editFolder = false;
      if (ChooseNfsFolder(src, nfsURL, games, &nfsFolderSetting))
        rescan = true;
      StartInput();
      focusPending = 3;
    }
    if (rescan)
    {
      rescan = false;
      PS5Nfs::Disconnect();
      error.clear();
      scan();
      cursor = cursorShown = -1;
      shownArt = nullptr;
      focusPending = 3;
    }
  }

  s_takeInput = false;
  for (auto &a : arts)
    if (a.second.tex)
      FreeTexture(a.second.tex);

  // a cleared screen while the game loads
  ClearScreen(0, 0);
  SwapScreen();

  printf("[ps5-menu] ROM picker: %s\n", quit ? "quit" : goBack ? "main menu" : chosen.c_str());
  fflush(stdout);
  if (goBack && back)
    *back = true;
  return quit || goBack ? std::string() : chosen;
}

int PS5Menu::Ask(const std::string &title, const std::string &text, const std::vector<std::string> &options)
{
  if (!s_ready)
    return 0;
  int focusPending = 3;
  int chosen = -2;
  StartInput();
  while (chosen == -2)
  {
    SDL_Event e;
    while (SDL_PollEvent(&e))
    {
      if (e.type == SDL_QUIT)
        chosen = -1;
    }
    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    ClearScreen(w, h);

    BeginFrame();
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(1300.0f, io.DisplaySize.x - 80), 0), ImGuiCond_Always);
    if (focusPending > 0)
      ImGui::SetNextWindowFocus();
    ImGui::Begin("##ask", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | GateFlags());
    Heading(title.c_str());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Spacing();
    for (size_t i = 0; i < options.size(); i++)
    {
      ImGui::PushID(int(i));
      if (i == 0)
        FocusHere(&focusPending);
      if (Row(options[i].c_str()))
        chosen = int(i);
      ImGui::PopID();
    }
    if (BackPressed())
      focusPending = 3;   // Circle would leave nothing selected: keep the cursor on the options
    ImGui::End();
    EndFrame();
    SwapScreen();
  }
  s_takeInput = false;
  ClearScreen(0, 0);
  SwapScreen();
  printf("[ps5-menu] \"%s\": %s\n", title.c_str(), chosen >= 0 ? options[chosen].c_str() : "quit");
  fflush(stdout);
  return chosen;
}

namespace
{
  // ---- main menu ---------------------------------------------------------

  // The Supermodel icon, built into the program
  ImTextureID LogoTexture()
  {
    if (s_logoTex)
      return s_logoTex;
    int w = 0, h = 0, comp = 0;
    unsigned char *pixels = stbi_load_from_memory(kSupermodelLogoPng, int(sizeof(kSupermodelLogoPng)), &w, &h, &comp, 4);
    if (!pixels)
      return 0;
    s_logoTex = MakeTexture(pixels, w, h);
    stbi_image_free(pixels);
    s_logoW = w;
    s_logoH = h;
    return s_logoTex;
  }

  void CentredText(const char *text, ImU32 colour, float scale = 1.0f)
  {
    ImGui::PushFont(nullptr, kFontSize * scale);
    float w = ImGui::CalcTextSize(text).x;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), (ImGui::GetWindowWidth() - w) * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }

  // Logo, name and version, centred
  void Masthead(float logoSize)
  {
    if (ImTextureID tex = LogoTexture())
    {
      float s = logoSize / float(std::max(s_logoW, s_logoH));
      ImVec2 size(float(s_logoW) * s, float(s_logoH) * s);
      ImGui::SetCursorPosX((ImGui::GetWindowWidth() - size.x) * 0.5f);
      ImGui::Image(ImTextureRef(tex), size);
    }
    CentredText("Supermodel", ImGui::GetColorU32(ImGuiCol_Text), 1.8f);
    // the PS5 port's build number, written by ps5/package.sh
    static std::string s_portVersion = []() {
      std::string v;
      if (FILE *f = fopen(PS5AppFile("assets/ps5-version.txt").c_str(), "r"))
      {
        char buf[64] = {};
        if (fgets(buf, sizeof(buf), f))
          v = buf;
        fclose(f);
      }
      while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == ' '))
        v.pop_back();
      return v;
    }();
    std::string sub = "Version " + SupermodelVersion();
    if (!s_portVersion.empty())
      sub += "   PS5 port " + s_portVersion;
    CentredText("Sega Model 3 arcade emulator", ImGui::GetColorU32(ImGuiCol_TextDisabled), 0.8f);
    CentredText(sub.c_str(), ImGui::GetColorU32(ImGuiCol_TextDisabled), 0.8f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
  }
}

bool PS5Menu::MainMenu(const Sources &src, const std::map<std::string, Game> &games, Util::Config::Node *config,
                       bool *launchStation)
{
  if (!s_ready)
    return true;

  enum class MPage { Main, Options, About };
  MPage page = MPage::Main;
  Context ctx;
  ctx.config = config;
  ctx.iniPath = src.iniPath;
  std::string source = src.source, nfsURL = src.nfsURL, nfsFolder = TrimSlashes(src.nfsFolder);
  int focusPending = 3, focusRow = 0;
  int result = -1;   // 0: select game, 1: quit
  bool editShare = false, editFolder = false;
  s_status.clear();
  s_refreshChoice = 0.0f;
  s_debugChoice.clear();
  StartInput();

  auto setPage = [&](MPage p, int row) {
    page = p;
    focusRow = row;
    focusPending = 3;
  };

  while (result < 0)
  {
    SDL_Event ev;
    while (SDL_PollEvent(&ev))   // ImGui gets them through the event watch
    {
      if (ev.type == SDL_QUIT)
        result = 1;
    }

    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    ClearScreen(w, h);

    BeginFrame();
    ImGuiIO &io = ImGui::GetIO();
    float width = page == MPage::Main ? 820.0f : 1240.0f;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(width, io.DisplaySize.x - 80), 0), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(io.DisplaySize.x, io.DisplaySize.y - 60));   // taller pages scroll
    if (focusPending > 0)
      ImGui::SetNextWindowFocus();
    ImGui::Begin("##mainmenu", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | GateFlags());

    if (page == MPage::Main)
    {
      Masthead(240.0f);
      // "Shelf": StubStation's shelf (Station/StationHost.h), in the Vulkan
      // build only, where Supermodel starts unless Options says the game list
      enum { RowSelect, RowStation, RowOptions, RowAbout, RowQuit };
      static const char *const names[] = { "Select game", "Shelf", "Options", "About", "Quit Supermodel" };
      std::vector<int> rows = { RowSelect };
      if (launchStation)
        rows.push_back(RowStation);
      rows.insert(rows.end(), { RowOptions, RowAbout, RowQuit });
      for (int i = 0; i < (int)rows.size(); i++)
      {
        if (i == focusRow)
          FocusHere(&focusPending);
        if (!Row(names[rows[i]]))
          continue;
        if (rows[i] == RowSelect)
          result = 0;
        else if (rows[i] == RowStation)
          result = 2;
        else if (rows[i] == RowOptions)
          setPage(MPage::Options, 0);
        else if (rows[i] == RowAbout)
          setPage(MPage::About, 0);
        else
          result = 1;
      }
      ImGui::Spacing();
      ImGui::TextDisabled("Cross: select   Hold L3+R3 in game: menu");
    }
    else if (page == MPage::Options)
    {
      Heading("Options");
      FocusHere(&focusPending);
      SettingsRows(ctx);
      s_action = Action::None;   // nothing is running: the next game starts with the saved settings

      ImGui::Spacing();
      ImGui::TextDisabled("ROM sets");
      {
        const char *names[] = { "PS5 and NFS share", "PS5 only", "NFS share only" };
        const char *keys[] = { "both", "local", "nfs" };
        int cur = source == "local" ? 1 : source == "nfs" ? 2 : source == "both" ? 0 : -1;
        int d = ValueRow("Games from", cur < 0 ? "Ask at first start" : names[cur]);
        if (d)
        {
          cur = cur < 0 ? (d > 0 ? 0 : 2) : (cur + d + 3) % 3;
          source = keys[cur];
          PS5Ini::SetGlobal(src.iniPath, { { "ROMSource", source } });
        }
      }
      if (launchStation)
      {
        bool list = PS5Ini::GetGlobal(src.iniPath, "StartIn") == "list";
        if (ValueRow("Start in", list ? "Game list" : "Shelf"))
          PS5Ini::SetGlobal(src.iniPath, { { "StartIn", list ? "shelf" : "list" } });
      }
      if (source != "local")
      {
        std::string shown = nfsURL.empty() ? std::string("(not set)") : nfsURL;
        if (ValueRow("NFS share", shown.c_str()))
          editShare = true;
        if (ValueRow("NFS ROM folder", nfsFolder.empty() ? "(search)" : nfsFolder.c_str()))
          editFolder = true;
      }
      DebugRows(ctx);
      ImGui::Spacing();
      if (Row("Back") || BackPressed())
        setPage(MPage::Main, launchStation ? 2 : 1);
      Status();
      ImGui::Spacing();
      ImGui::TextDisabled("Left/Right: change   Cross: edit   Circle: back");
    }
    else
    {
      Masthead(160.0f);
      ImGui::PushTextWrapPos(0.0f);
      ImGui::TextUnformatted("Copyright 2003-2026 The Supermodel Team: Bart Trzynadlowski, Nik Henson, Ian Curtis and contributors. "
                             "Supermodel also runs Sega Model 1, Model 2 and System 32 games.");
      ImGui::Spacing();
      ImGui::TextUnformatted("Free software under the GNU General Public License, version 3. "
                             "Source and manual: www.supermodel3.com and github.com/trzy/Supermodel.");
      ImGui::Spacing();
      ImGui::TextDisabled("Thanks to Ville Linde, Stefano Teso, ElSemi, R. Belmont, Naibo Zhang, krom, Andrew Lewis, The Guru, "
                          "Brian Troha and The Dumping Union, Charles MacDonald, Andreas Naive, Olivier Galibert, David Haywood and MAME.");
      ImGui::Spacing();
      ImGui::TextDisabled("PS5 port built on the PS5 OpenGL driver and SDL2 port by darkxex. Includes Dear ImGui (Omar Cornut), "
                          "libnfs (Ronnie Sahlberg), stb_image (Sean Barrett), zlib and minizip.");
      ImGui::Spacing();
      ImGui::TextUnformatted("Use only ROM sets of games that you own.");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      FocusHere(&focusPending);
      if (Row("Back") || BackPressed())
        setPage(MPage::Main, launchStation ? 3 : 2);
    }

    ImGui::End();
    EndFrame();
    SwapScreen();

    // the keyboard draws its own frames, so it runs after this one
    if (editShare)
    {
      editShare = false;
      std::string url = nfsURL.empty() ? std::string(kNfsShareSuggestion) : nfsURL;
      if (EditText("NFS share", "nfs://server/export/folder/  (for a Synology: nfs://<NAS address>/volume1/<shared folder>/)", &url) && url != nfsURL)
      {
        nfsURL = url;
        PS5Ini::SetGlobal(src.iniPath, { { "NFSShare", "\"" + nfsURL + "\"" } });
        remove((src.configDir + "nfs-rom-folder-v2.txt").c_str());   // search the new share
      }
      StartInput();
      focusPending = 3;
    }
    if (editFolder)
    {
      editFolder = false;
      ChooseNfsFolder(src, nfsURL, games, &nfsFolder);
      PS5Nfs::Disconnect();
      StartInput();
      focusPending = 3;
    }
  }

  s_takeInput = false;
  ClearScreen(0, 0);
  SwapScreen();
  printf("[ps5-menu] main menu: %s\n", result == 0 ? "select game" : result == 2 ? "launch SS" : "quit");
  fflush(stdout);
  if (launchStation)
    *launchStation = result == 2;
  return result == 0 || result == 2;
}

bool PS5Menu::TogglePressed()
{
  // L3 and R3 held together for half a second (the Station apps' menu), or F10
  static Uint32 s_since = 0;
  static bool s_fired = false, s_keyWas = false;
  const Uint32 now = SDL_GetTicks();
  bool pressed = false;
  // (on a G29: its L3 and R3 too, through AnyControllerButton, or + and -
  // beside the red dial held together)
  PS5Wheel::State wheel;
  const bool wheelPair = PS5Wheel::Get(&wheel) && wheel.plus && wheel.minus;
  if ((AnyControllerButton(SDL_CONTROLLER_BUTTON_LEFTSTICK) && AnyControllerButton(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) || wheelPair)
  {
    if (!s_since)
      s_since = now ? now : 1;
    if (!s_fired && now - s_since >= 500)
      pressed = s_fired = true;
  }
  else
  {
    s_since = 0;
    s_fired = false;
  }
  const Uint8 *keys = SDL_GetKeyboardState(nullptr);
  const bool key = keys && keys[SDL_SCANCODE_F10];
  pressed |= key && !s_keyWas;
  s_keyWas = key;
  return pressed;
}

int PS5Menu::TouchpadGesture()
{
  // a press, once let go (the test menu is in the in-game menu, not on a
  // hold): the pad's player, 1-4 (its JOYn), or 0
  static bool s_down[4] = {};
  const int pads = std::min(SDL_NumJoysticks(), 4);
  for (int j = 0; j < 4; j++)
  {
    SDL_GameController *gc = j < pads ? SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(j)) : nullptr;
    const bool down = gc && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_TOUCHPAD);
    if (down)
      s_down[j] = true;
    else if (s_down[j])
    {
      s_down[j] = false;
      #ifdef SUPERMODEL_PS5_VULKAN
      return PS5Gyro::PlayerOf(j) + 1;
#else
      return j + 1;
#endif
    }
  }
  return 0;
}

bool PS5Menu::PadButton(SDL_GameControllerButton b)
{
  return AnyControllerButton(b);
}

void PS5Menu::Open()
{
  if (!s_ready)
    return;
  s_open = true;
  StartInput();
  SetPage(Page::Main);
  s_status.clear();
  printf("[ps5-menu] opened\n");
  fflush(stdout);
}

void PS5Menu::Close()
{
  if (s_open)
  {
    s_open = false;
    s_takeInput = false;
    printf("[ps5-menu] closed\n");
    fflush(stdout);
  }
}

bool PS5Menu::IsOpen()
{
  return s_open;
}

bool PS5Menu::ButtonsReleased()
{
  if (AnyControllerButton(SDL_CONTROLLER_BUTTON_A) || AnyControllerButton(SDL_CONTROLLER_BUTTON_B) ||
      AnyControllerButton(SDL_CONTROLLER_BUTTON_TOUCHPAD) || AnyControllerButton(SDL_CONTROLLER_BUTTON_LEFTSTICK) ||
      AnyControllerButton(SDL_CONTROLLER_BUTTON_RIGHTSTICK))
    return false;
  const Uint8 *keys = SDL_GetKeyboardState(nullptr);
  return !(keys && (keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_ESCAPE] || keys[SDL_SCANCODE_F10]));
}

void PS5Menu::Draw(const Context &ctx)
{
  if (!s_ready || !s_open)
    return;

  BeginFrame();
  ImGuiIO &io = ImGui::GetIO();
  ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 120));
  if (BeginPanel("##menu", s_page == Page::Settings ? 980.0f : 760.0f))
  {
    switch (s_page)
    {
    case Page::Main:        DrawMain(ctx); break;
    case Page::Settings:    DrawSettings(ctx); break;
    case Page::ConfirmQuit: DrawConfirmQuit(); break;
    }
  }
  ImGui::End();
  EndFrame();
}

void PS5Menu::SetLook(const std::string &font, uint32_t pill, uint32_t text, uint32_t focus)
{
  s_lookPill = pill;
  s_lookText = text;
  s_lookFocus = focus;
  if (!s_ready || font.empty())
    return;
  // (outside a frame: the backend makes the atlas's textures as they are needed)
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  ImFont *f = font == s_lookFontPath ? s_lookFont : ImGui::GetIO().Fonts->AddFontFromFileTTF(font.c_str(), 26.0f, &cfg);
  if (f)
  {
    s_lookFont = f;
    s_lookFontPath = font;
    ImGui::GetIO().FontDefault = f;   // the questions and status screens too
  }
  else
    printf("[ps5-menu] theme font %s won't load: messages keep the menu's\n", font.c_str());
  // their colours: the theme's
  auto col = [](uint32_t c, float a) {
    return ImVec4(((c >> 16) & 0xff) / 255.0f, ((c >> 8) & 0xff) / 255.0f, (c & 0xff) / 255.0f, a);
  };
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowRounding = 24.0f;
  style.FrameRounding = 12.0f;
  style.Colors[ImGuiCol_WindowBg] = col(pill, 0.96f);
  style.Colors[ImGuiCol_Text] = col(text, 1.0f);
  style.Colors[ImGuiCol_TextDisabled] = col(text, 0.6f);
  style.Colors[ImGuiCol_Header] = col(focus, 0.35f);
  style.Colors[ImGuiCol_HeaderHovered] = col(focus, 0.55f);
  style.Colors[ImGuiCol_HeaderActive] = col(focus, 0.75f);
  style.Colors[ImGuiCol_NavCursor] = col(focus, 1.0f);
  style.Colors[ImGuiCol_PlotHistogram] = col(focus, 1.0f);
}

void PS5Menu::Notify(const std::string &text)
{
  s_toast = text;
  s_toastStart = SDL_GetTicks();
  s_toastUntil = s_toastStart + 3000;
}

void PS5Menu::NotifyLive(const std::string &text, float seconds)
{
  const uint32_t now = SDL_GetTicks();
  if (s_toast.empty() || now >= s_toastUntil)
    s_toastStart = now;   // a new toast: slides up; one still up keeps its place
  s_toast = text;
  s_toastUntil = now + (uint32_t)(seconds * 1000.0f);
}

void PS5Menu::ShowGameHelp(float seconds, bool testMenu)
{
  s_helpTestMenu = testMenu;
  s_helpStart = SDL_GetTicks();
  s_helpUntil = seconds > 0 ? s_helpStart + (uint32_t)(seconds * 1000.0f) : 0;
}

void PS5Menu::ShowTip(const std::string &title, const std::vector<std::string> &lines)
{
  s_tipTitle = title;
  s_tipLines = lines;
  s_tipStart = SDL_GetTicks();
  s_tipUntil = s_tipStart + 60000;
  s_tipCrossHeld = true;
}

void PS5Menu::DrawGameOverlay(const Crosshair c[2], float vx, float vy, float vw, float vh, const char *corner)
{
  const uint32_t now = SDL_GetTicks();
  const bool toast = !s_toast.empty() && now < s_toastUntil;
  const bool help = s_helpUntil && now < s_helpUntil;
  // the tip: closed by a press of Cross (one held as it came up let go first)
  if (s_tipUntil && !s_open)
  {
    const bool cross = AnyControllerButton(SDL_CONTROLLER_BUTTON_A);
    if (!cross)
      s_tipCrossHeld = false;
    else if (!s_tipCrossHeld && now - s_tipStart > 500)
      s_tipUntil = now;   // fades out from here
  }
  const bool tip = s_tipUntil && now < s_tipUntil + 300;
  if (!tip)
    s_tipUntil = 0;
  if (!s_ready || s_open || !(c[0].show || c[1].show || (corner && *corner) || toast || help || tip))
    return;

  BeginFrame();
  ImGuiIO &io = ImGui::GetIO();
  ImDrawList *dl = ImGui::GetForegroundDrawList();
  ImFont *font = s_lookFont ? s_lookFont : ImGui::GetFont();
  const float scale = io.DisplaySize.y / 1080.0f;
  if (corner && *corner)
  {
    // the frame rate or the test menu's hint: a small pill at the top left, in the theme
    const float size = 24.0f * scale;
    const ImVec2 at(32.0f * scale, 28.0f * scale);
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, corner);
    const float h = ts.y + 20.0f * scale;
    dl->AddRectFilled(ImVec2(at.x - 18 * scale, at.y - 10 * scale), ImVec2(at.x + ts.x + 18 * scale, at.y - 10 * scale + h),
                      FromARGB(s_lookPill), h * 0.5f);
    dl->AddText(font, size, at, FromARGB(s_lookText), corner);
  }
  if (help)
  {
    // the buttons' help as the game starts: a panel at the bottom left, fading in and out
    // (the D-pad's Test and Service with Enable Test Menu on for the game)
    static const char *const lines[][2] = { { "L3 + R3 (hold)", "Menu" }, { "Touchpad", "Insert coin" }, { "Options", "Start" },
                                                     { "D-pad up", "Test menu" }, { "D-pad down", "Service" } };
    const int N_LINES = s_helpTestMenu ? 5 : 3;
    const float shown = (now - s_helpStart) / 1000.0f, left = (s_helpUntil - now) / 1000.0f;
    const float a = left < 0.4f ? left / 0.4f : shown < 0.25f ? shown / 0.25f : 1.0f;
    const float size = 26.0f * scale, line = 40.0f * scale, pad = 24.0f * scale;
    float keyW = 0, nameW = 0;
    for (int i = 0; i < N_LINES; i++)
    {
      keyW = std::max(keyW, font->CalcTextSizeA(size, FLT_MAX, 0.0f, lines[i][0]).x);
      nameW = std::max(nameW, font->CalcTextSizeA(size, FLT_MAX, 0.0f, lines[i][1]).x);
    }
    const float gap = 28.0f * scale, w = pad * 2 + keyW + gap + nameW, h = pad * 2 + line * N_LINES - (line - size);
    const float x = 48.0f * scale, y = io.DisplaySize.y - 48.0f * scale - h;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), FromARGB(s_lookPill, a), 18.0f * scale);
    for (int i = 0; i < N_LINES; i++)
    {
      const float ly = y + pad + i * line;
      dl->AddText(font, size, ImVec2(x + pad, ly), FromARGB(s_lookFocus, a), lines[i][0]);
      dl->AddText(font, size, ImVec2(x + pad + keyW + gap, ly), FromARGB(s_lookText, a), lines[i][1]);
    }
  }
  if (tip)
  {
    // the tip: a panel in the middle, its title in the accent, "Cross: OK" at the bottom right
    const float shown = (now - s_tipStart) / 1000.0f;
    const float a = now >= s_tipUntil ? 1.0f - (now - s_tipUntil) / 300.0f : shown < 0.25f ? shown / 0.25f : 1.0f;
    const float titleSize = 34.0f * scale, size = 26.0f * scale, line = 38.0f * scale, pad = 36.0f * scale;
    const char *ok = "Cross: OK";
    float w = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, s_tipTitle.c_str()).x;
    for (const std::string &l : s_tipLines)
      w = std::max(w, font->CalcTextSizeA(size, FLT_MAX, 0.0f, l.c_str()).x);
    w += pad * 2;
    const float h = pad * 2 + titleSize + 20.0f * scale + line * s_tipLines.size() + 16.0f * scale + size;
    const float x = (io.DisplaySize.x - w) * 0.5f, y = (io.DisplaySize.y - h) * 0.5f;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), FromARGB(s_lookPill, a * 0.96f), 22.0f * scale);
    dl->AddText(font, titleSize, ImVec2(x + pad, y + pad), FromARGB(s_lookFocus, a), s_tipTitle.c_str());
    float ly = y + pad + titleSize + 20.0f * scale;
    for (const std::string &l : s_tipLines)
    {
      dl->AddText(font, size, ImVec2(x + pad, ly), FromARGB(s_lookText, a), l.c_str());
      ly += line;
    }
    const float okW = font->CalcTextSizeA(size, FLT_MAX, 0.0f, ok).x;
    dl->AddText(font, size, ImVec2(x + w - pad - okW, ly + 16.0f * scale), FromARGB(s_lookFocus, a), ok);
  }
  if (toast)
  {
    // the Station's toast: slides up in its first 150 ms, fades out in its last 300
    const float shown = (now - s_toastStart) / 1000.0f, left = (s_toastUntil - now) / 1000.0f;
    const float a = left < 0.3f ? left / 0.3f : 1.0f;
    const float rise = shown < 0.15f ? (1.0f - shown / 0.15f) * 24.0f : 0.0f;
    const float size = 26.0f * scale, h = 64.0f * scale;
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, s_toast.c_str());
    const float w = ts.x + 96.0f * scale;
    const float x = (io.DisplaySize.x - w) * 0.5f, y = io.DisplaySize.y - (190.0f - rise) * scale;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), FromARGB(s_lookPill, a), h * 0.5f);
    // its icon: an "i" in a ring of the accent
    const ImVec2 ic(x + 36.0f * scale, y + h * 0.5f);
    dl->AddCircle(ic, 13.0f * scale, FromARGB(s_lookFocus, a), 24, 2.5f * scale);
    dl->AddRectFilled(ImVec2(ic.x - 1.5f * scale, ic.y - 2.0f * scale), ImVec2(ic.x + 1.5f * scale, ic.y + 7.0f * scale), FromARGB(s_lookFocus, a));
    dl->AddCircleFilled(ImVec2(ic.x, ic.y - 6.5f * scale), 1.9f * scale, FromARGB(s_lookFocus, a));
    dl->AddText(font, size, ImVec2(x + 62.0f * scale, y + (h - ts.y) * 0.5f), FromARGB(s_lookText, a), s_toast.c_str());
  }
  const float px = vx * io.DisplaySize.x, py = vy * io.DisplaySize.y;
  const float pw = vw * io.DisplaySize.x, ph = vh * io.DisplaySize.y;
  // The OpenGL build's vector crosshair (Crosshair.cpp): four triangles
  // pointing at the spot, sized in units of the picture's width.
  const float base = 0.01f * pw, height = 0.02f * pw, dist = 0.004f * pw;
  for (int i = 0; i < 2; i++)
  {
    if (!c[i].show)
      continue;
    const float x = px + c[i].x * pw, y = py + c[i].y * ph;
    const ImU32 col = i ? IM_COL32(0, 255, 0, 255) : IM_COL32(255, 0, 0, 255);
    dl->AddTriangleFilled(ImVec2(x, y + dist), ImVec2(x + base / 2, y + dist + height), ImVec2(x - base / 2, y + dist + height), col);
    dl->AddTriangleFilled(ImVec2(x, y - dist), ImVec2(x - base / 2, y - dist - height), ImVec2(x + base / 2, y - dist - height), col);
    dl->AddTriangleFilled(ImVec2(x - dist, y), ImVec2(x - dist - height, y + base / 2), ImVec2(x - dist - height, y - base / 2), col);
    dl->AddTriangleFilled(ImVec2(x + dist, y), ImVec2(x + dist + height, y - base / 2), ImVec2(x + dist + height, y + base / 2), col);
  }
  EndFrame();
}

PS5Menu::Action PS5Menu::TakeAction()
{
  Action a = s_action;
  s_action = Action::None;
  return a;
}

void PS5Menu::SetStatus(const std::string &text)
{
  s_status = text;
  s_statusUntil = SDL_GetTicks() + 4000;
  if (!s_open)
    Notify(text);   // over the game: the Station's toast
}
