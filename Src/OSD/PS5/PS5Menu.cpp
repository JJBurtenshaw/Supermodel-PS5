/*
 * Supermodel PS5 port: controller menus drawn with Dear ImGui.
 * See PS5Menu.h.
 */
#include "PS5Menu.h"
#include "PS5IniEdit.h"

#include <SDL.h>
#include <GL/glew.h>
#include <dirent.h>
#include <sys/stat.h>
#include <cerrno>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Pkgs/imgui/imgui.h"
#include "Pkgs/imgui/imgui_impl_opengl3.h"
#include "Pkgs/imgui/imgui_impl_sdl2.h"
#include "Version.h"

namespace
{
  SDL_Window *s_window = nullptr;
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

  enum class Page { Main, Settings, ConfirmQuit };
  Page s_page = Page::Main;

  constexpr float kFontSize = 34.0f;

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

  void BeginFrame()
  {
    if (s_gate && PS5Menu::ButtonsReleased())
      s_gate = false;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
  }

  void EndFrame()
  {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  }

  bool BackPressed()
  {
    return !s_gate && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
  }

  bool AnyControllerButton(SDL_GameControllerButton b)
  {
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
    if (Row("Insert coin"))
    {
      s_action = PS5Menu::Action::InsertCoin;
      PS5Menu::Close();
    }
    if (Row("Test menu (R3 Test, L3 Service)"))
    {
      s_action = PS5Menu::Action::TestButton;
      PS5Menu::Close();
    }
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
    ImGui::TextDisabled("Circle or touchpad: resume");

    if (BackPressed())
      PS5Menu::Close();
  }

  void DrawSettings(const PS5Menu::Context &ctx)
  {
    Util::Config::Node &cfg = *ctx.config;
    Heading("Settings");

    FocusHere(&s_focusFirst);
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
        s_action = PS5Menu::Action::VideoChanged;
      }
    }

    {
      // the sound board's timing is set when a game starts, so a change is
      // saved and used from the next game start; the row shows the saved choice
      if (s_refreshChoice == 0.0f)
        s_refreshChoice = cfg["RefreshRate"].ValueAs<float>();
      bool arcade = s_refreshChoice < 59.0f;
      if (ValueRow("Frame rate", arcade ? "57.524 Hz (arcade, VRR)" : "60 Hz"))
      {
        arcade = !arcade;
        s_refreshChoice = arcade ? 57.524f : 60.0f;
        Save(ctx, "RefreshRate", arcade ? "57.524" : "60");
        PS5Menu::SetStatus("Frame rate: used from the next game start");
      }
    }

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

  if (!ImGui_ImplSDL2_InitForOpenGL(window, SDL_GL_GetCurrentContext()) || !ImGui_ImplOpenGL3_Init("#version 410"))
  {
    printf("[ps5-menu] ImGui backend init failed\n");
    ImGui::DestroyContext();
    return false;
  }
  ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_AutoAll);
  SDL_AddEventWatch(EventWatch, nullptr);
  s_ready = true;
  printf("[ps5-menu] ready\n");
  return true;
}

void PS5Menu::Shutdown()
{
  if (!s_ready)
    return;
  SDL_DelEventWatch(EventWatch, nullptr);
  s_ready = false;
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
}

std::string PS5Menu::PickROM(const std::string &romDir, const std::map<std::string, Game> &games,
                             const std::string &lastROM, const std::string &error)
{
  if (!s_ready)
    return std::string();

  struct Entry { std::string file, title, info; };
  std::vector<Entry> entries;
  int focus = 0;
  auto scan = [&]()
  {
    entries.clear();
    // Two ways, joined: the directory listing, and a check for <name>.zip of
    // every game in Games.xml (the PS5's directory listing has returned
    // nothing for a folder that holds zips).
    std::vector<std::string> files;
    errno = 0;
    if (DIR *d = opendir(romDir.c_str()))
    {
      int n = 0;
      while (dirent *e = readdir(d))
      {
        n++;
        std::string name = e->d_name;
        if (n <= 6)
          printf("[ps5-menu]   entry \"%s\" (%zu chars)\n", name.c_str(), name.size());
        if (name.size() >= 5 && Lower(name.substr(name.size() - 4)) == ".zip")
          files.push_back(name);
      }
      closedir(d);
      printf("[ps5-menu] listing %s: %d entries, %zu zip\n", romDir.c_str(), n, files.size());
    }
    else
      printf("[ps5-menu] listing %s failed: errno %d (%s)\n", romDir.c_str(), errno, strerror(errno));
    size_t listed = files.size();
    for (auto &g : games)
    {
      for (const std::string &name : { g.first + ".zip", g.first + ".ZIP" })
      {
        struct stat st;
        if (stat((romDir + "/" + name).c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
            std::find_if(files.begin(), files.end(), [&](const std::string &f) { return Lower(f) == Lower(name); }) == files.end())
          files.push_back(name);
      }
    }
    printf("[ps5-menu] found by name from Games.xml: %zu\n", files.size() - listed);

    for (const std::string &name : files)
    {
      Entry en;
      en.file = name;
      std::string base = Lower(name.substr(0, name.size() - 4));
      auto it = games.find(base);
      if (it != games.end())
      {
        const Game &g = it->second;
        en.title = g.title;
        if (!g.version.empty())
          en.title += " (" + g.version + ")";
        if (g.year)
          en.info = std::to_string(g.year) + "  ";
        en.info += g.manufacturer + "   " + name;
      }
      else
      {
        en.title = name.substr(0, name.size() - 4);
        en.info = name + "  (not in Games.xml)";
      }
      entries.push_back(en);
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return Lower(a.title) < Lower(b.title); });

    focus = 0;
    for (size_t i = 0; i < entries.size(); i++)
      if (entries[i].file == lastROM)
        focus = int(i);
    printf("[ps5-menu] ROM picker: %zu zip files in %s\n", entries.size(), romDir.c_str());
    fflush(stdout);
  };
  scan();

  int focusPending = 3;
  bool rescan = false;
  StartInput();
  std::string chosen;
  bool quit = false;
  while (chosen.empty() && !quit)
  {
    SDL_Event e;
    while (SDL_PollEvent(&e))   // ImGui gets them through the event watch
    {
      if (e.type == SDL_QUIT)
        quit = true;
    }

    int w = 0, h = 0;
    SDL_GetWindowSize(s_window, &w, &h);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    BeginFrame();
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(1400.0f, io.DisplaySize.x - 80), io.DisplaySize.y - 120), ImGuiCond_Always);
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

    float footer = ImGui::GetFrameHeightWithSpacing() * 1.2f;
    ImGui::BeginChild("##list", ImVec2(0, -footer), ImGuiChildFlags_NavFlattened, GateFlags());
    if (entries.empty())
    {
      ImGui::Spacing();
      ImGui::TextWrapped("No ROM sets found. Copy your own ROM zips (for example scud.zip) to %s over FTP, then choose Refresh.", romDir.c_str());
      ImGui::Spacing();
      FocusHere(&focusPending);
      if (Row("Refresh"))
        rescan = true;   // after this frame is finished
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
      ImVec2 min = ImGui::GetItemRectMin();
      ImDrawList *dl = ImGui::GetWindowDrawList();
      dl->AddText(ImVec2(min.x + 10, min.y + 4), ImGui::GetColorU32(ImGuiCol_Text), entries[i].title.c_str());
      dl->AddText(nullptr, kFontSize * 0.7f, ImVec2(min.x + 10, min.y + kFontSize + 8), ImGui::GetColorU32(ImGuiCol_TextDisabled), entries[i].info.c_str());
      if (activated)
        chosen = romDir + "/" + entries[i].file;
      ImGui::PopID();
    }
    ImGui::Spacing();
    if (Row("Quit Supermodel"))
      quit = true;
    ImGui::EndChild();
    ImGui::TextDisabled("Cross: play   Touchpad in game: menu   Hold Options: quit");
    ImGui::End();
    EndFrame();
    SDL_GL_SwapWindow(s_window);
    if (rescan)
    {
      rescan = false;
      scan();
      focusPending = 3;
    }

    // Holding Options for 2 seconds quits here too
    static uint32_t s_optionsSince = 0;
    if (AnyControllerButton(SDL_CONTROLLER_BUTTON_START))
    {
      if (!s_optionsSince)
        s_optionsSince = SDL_GetTicks() | 1;
      else if (SDL_GetTicks() - s_optionsSince > 2000)
        quit = true;
    }
    else
      s_optionsSince = 0;
  }

  s_takeInput = false;

  // a cleared screen while the game loads
  glClear(GL_COLOR_BUFFER_BIT);
  SDL_GL_SwapWindow(s_window);

  printf("[ps5-menu] ROM picker: %s\n", quit ? "quit" : chosen.c_str());
  fflush(stdout);
  return quit ? std::string() : chosen;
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
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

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
    ImGui::End();
    EndFrame();
    SDL_GL_SwapWindow(s_window);
  }
  s_takeInput = false;
  glClear(GL_COLOR_BUFFER_BIT);
  SDL_GL_SwapWindow(s_window);
  printf("[ps5-menu] \"%s\": %s\n", title.c_str(), chosen >= 0 ? options[chosen].c_str() : "quit");
  fflush(stdout);
  return chosen;
}

bool PS5Menu::TogglePressed()
{
  static bool s_wasDown = false;
  bool down = AnyControllerButton(SDL_CONTROLLER_BUTTON_TOUCHPAD);
  const Uint8 *keys = SDL_GetKeyboardState(nullptr);
  if (keys && keys[SDL_SCANCODE_F10])
    down = true;
  bool pressed = down && !s_wasDown;
  s_wasDown = down;
  return pressed;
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
      AnyControllerButton(SDL_CONTROLLER_BUTTON_TOUCHPAD))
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
}
