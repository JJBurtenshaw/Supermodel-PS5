/*
 * Supermodel PS5 port: controller menus drawn with Dear ImGui.
 * See PS5Menu.h.
 */
#include "PS5Menu.h"
#include "PS5IniEdit.h"
#include "PS5Nfs.h"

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

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "Pkgs/stb_image.h"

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
    GLuint tex = 0;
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
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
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
    SDL_GL_SwapWindow(s_window);
  }

  // Finds the folder on the share with the most ROM sets named in Games.xml
  // (the share's own folder and up to three levels below it).
  std::string FindNfsRomFolder(const std::map<std::string, Game> &games)
  {
    struct Item { std::string path; int depth; };
    std::vector<Item> queue = { { "", 0 } };
    std::string best;
    int bestCount = 0, visited = 0;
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
    }
    printf("[ps5-nfs] searched %d folders: best \"%s\" with %d ROM sets\n", visited, best.c_str(), bestCount);
    fflush(stdout);
    return bestCount ? best : std::string("\x01");   // \x01: none found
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
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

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
        if (ImGui::Button(label, ImVec2(key, key)))
          value += *c;
      }
      if (r == 4)
      {
        ImGui::SameLine();
        if (ImGui::Button("Space", ImVec2(key * 2 + 8, key)))
          value += ' ';
        ImGui::SameLine();
        if (ImGui::Button(shift ? "abc" : "ABC", ImVec2(key * 2 + 8, key)))
          shift = !shift;
        ImGui::SameLine();
        if (ImGui::Button("Delete", ImVec2(key * 2 + 8, key)) && !value.empty())
          value.pop_back();
        ImGui::SameLine();
        if (ImGui::Button("Clear", ImVec2(key * 2 + 8, key)))
          value.clear();
      }
    }
    ImGui::Spacing();
    if (ImGui::Button("Done", ImVec2(key * 4, key)))
      result = 1;
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(key * 4, key)))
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
    SDL_GL_SwapWindow(s_window);
  }
  s_takeInput = false;
  if (result == 1)
    *text = value;
  printf("[ps5-menu] \"%s\": %s\n", title.c_str(), result == 1 ? value.c_str() : "(cancelled)");
  fflush(stdout);
  return result == 1;
}

std::string PS5Menu::PickROM(const Sources &src, const std::map<std::string, Game> &games,
                             const std::string &lastROM, const std::string &errorIn)
{
  if (!s_ready)
    return std::string();

  const std::string &romDir = src.romDir;
  std::string error = errorIn;
  std::string source = src.source, nfsURL = src.nfsURL, nfsFolderSetting = src.nfsFolder;

  // First start: where are the ROMs?
  if (source != "local" && source != "nfs" && source != "both")
  {
    int c = Ask("Where are your ROM sets?",
                "Choose where the game list comes from. You can change this, and the NFS share's address, "
                "at the bottom of the game list.\n\nOn the PS5: zips in " + romDir + ".\n"
                "On an NFS share: a network folder (NFSv3); a chosen game is copied to the PS5 first.",
                { "On the PS5", "On an NFS share", "Both" });
    if (c < 0)
      return std::string();
    source = c == 0 ? "local" : c == 1 ? "nfs" : "both";
    PS5Ini::SetGlobal(src.iniPath, { { "ROMSource", source } });
    if (source != "local")
    {
      std::string url = nfsURL.empty() ? std::string("nfs://") : nfsURL;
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
        const std::string cacheFile = src.configDir + "nfs-rom-folder.txt";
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
          nfsStatus = "No ROM sets found on " + PS5Nfs::Describe() + " (set NFSROMFolder in Supermodel.ini)";
        }
        else
        {
          std::vector<PS5Nfs::Entry> list;
          PS5Nfs::List(nfsFolder, &list);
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
        glDeleteTextures(1, &oldest->second.tex);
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
    GLint prev = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev);
    glGenTextures(1, &art.tex);
    glBindTexture(GL_TEXTURE_2D, art.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glBindTexture(GL_TEXTURE_2D, GLuint(prev));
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
  bool quit = false;
  while (chosen.empty() && !quit)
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
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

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
    if (Row("Quit Supermodel"))
      quit = true;
    ImGui::EndChild();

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
        ImGui::Image(ImTextureRef((ImTextureID)(intptr_t)shownArt->tex), size);
      }
      ImGui::EndChild();
    }

    ImGui::TextDisabled("Cross: play   Touchpad in game: menu   Hold Options: quit");
    ImGui::End();
    EndFrame();
    SDL_GL_SwapWindow(s_window);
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
      std::string url = nfsURL.empty() ? std::string("nfs://") : nfsURL;
      if (EditText("NFS share", "nfs://server/export/folder/  (for a Synology: nfs://<NAS address>/volume1/<shared folder>/)", &url) && url != nfsURL)
      {
        nfsURL = url;
        PS5Ini::SetGlobal(src.iniPath, { { "NFSShare", "\"" + nfsURL + "\"" } });
        remove((src.configDir + "nfs-rom-folder.txt").c_str());   // search the new share
        rescan = true;
      }
      focusPending = 3;
    }
    if (editFolder)
    {
      editFolder = false;
      std::string folder = nfsFolderSetting;
      if (EditText("NFS ROM folder", "The folder under the share that holds the zips, e.g. Games/MAME/roms. Clear it to search the share.", &folder) && folder != nfsFolderSetting)
      {
        nfsFolderSetting = folder;
        PS5Ini::SetGlobal(src.iniPath, { { "NFSROMFolder", "\"" + folder + "\"" } });
        remove((src.configDir + "nfs-rom-folder.txt").c_str());
        rescan = true;
      }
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
  for (auto &a : arts)
    if (a.second.tex)
      glDeleteTextures(1, &a.second.tex);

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
