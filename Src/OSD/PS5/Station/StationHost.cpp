/*
 * Supermodel PS5 port (Vulkan): StubStation's shelf inside Supermodel. See
 * StationHost.h. The Station's side is station.o (StubStation-PS5's
 * tools/build-embedded.sh, src/embed.h); this file is the host's: the screen
 * (PS5Vk), the ROM folder and the games' titles.
 */
#include "StationHost.h"

#include <cstdio>
#include <cstring>
#include <mutex>
#include <cctype>
#include <vector>
#include <SDL.h>

#include "OSD/PS5/Vulkan/VkPresenter.h"

extern "C"
{
  // StubStation-PS5's src/embed.h
  typedef struct
  {
    void *instance, *gpu, *device, *queue;
    uint32_t family;
    int format;
    int width, height;
    int frames;
    void *get_instance_proc_addr;
  } EmbedScreen;
  typedef void (*EmbedDrawFn)(void *command_buffer, int phase, int slot, void *user);
  int station_embedded_run(char *path, size_t size);
  typedef bool (*EmbedProgressFn)(uint64_t done, uint64_t total, void *user);
  bool station_embedded_copy(const char *from, const char *to, EmbedProgressFn progress, void *user, char *error,
                             size_t size);
}

namespace
{
  std::string s_romDir;
  std::string s_nfsShare;                         // nfs://server/export/ROM folder, or ""
  std::map<std::string, std::string> s_titles;   // zip name (no .zip) -> title
  std::mutex s_titlesLock;                        // the shelf scans on a thread of its own
}

extern "C"
{
  bool embed_screen(EmbedScreen *screen)
  {
    if (!PS5Vk::IsOpen())
      return false;
    PS5Vk::Handles h = PS5Vk::GetHandles();
    screen->instance = h.instance;
    screen->gpu = h.gpu;
    screen->device = h.device;
    screen->queue = h.queue;
    screen->family = h.queueFamily;
    screen->format = h.colorFormat;
    screen->width = PS5Vk::ScreenWidth();
    screen->height = PS5Vk::ScreenHeight();
    screen->frames = PS5Vk::FramesInFlight();
    screen->get_instance_proc_addr = PS5Vk::GetInstanceProcAddr();
    return h.device != nullptr;
  }

  bool embed_present(EmbedDrawFn draw, void *user)
  {
    PS5Vk::Picture p;
    p.scene = (PS5Vk::SceneFn)draw;   // the same signature
    p.sceneUser = user;
    return PS5Vk::Present(p);
  }

  bool embed_present_rgba(const uint32_t *pixels, int width, int height, int pitch_pixels)
  {
    return PS5Vk::PresentRGBA(pixels, width, height, pitch_pixels, 0, true);
  }

  double embed_display_hz(void)
  {
    return PS5Vk::DisplayHz();
  }

  const char *embed_describe(void)
  {
    static char text[96];
    snprintf(text, sizeof(text), "%dx%d @ %.2f Hz", PS5Vk::ScreenWidth(), PS5Vk::ScreenHeight(), PS5Vk::DisplayHz());
    return text;
  }

  const char *embed_nfs_share(void)
  {
    return s_nfsShare.c_str();
  }

  const char *embed_games_dir(void)
  {
    return s_romDir.c_str();
  }

  bool embed_game_title(const char *path, char *title, size_t size)
  {
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    std::string key(name);
    if (key.size() > 4 && strcasecmp(key.c_str() + key.size() - 4, ".zip") == 0)
      key.resize(key.size() - 4);
    std::lock_guard<std::mutex> lock(s_titlesLock);
    auto it = s_titles.find(key);
    if (it == s_titles.end())
      return false;
    snprintf(title, size, "%s", it->second.c_str());
    return true;
  }

  // The SDK platform layer's fclose and fflush, which the Station's NFS file
  // layer calls for every FILE that isn't one of its own: this title is
  // linked with RADV's --wrap=fclose/fflush, so plain fclose and fflush are
  // the platform's.
  int ps5_memstream_fclose(FILE *f)
  {
    return fclose(f);
  }

  int ps5_memstream_fflush(FILE *f)
  {
    return fflush(f);
  }
}

namespace PS5Station
{
  bool Run(const PS5Menu::Sources &src, const std::map<std::string, Game> &games, std::string *rom, std::string *error)
  {
    const std::string &romDir = src.romDir;
    {
      std::lock_guard<std::mutex> lock(s_titlesLock);
      s_romDir = romDir;
      s_nfsShare = PS5Menu::NfsRomFolderURL(src);
      s_titles.clear();
      for (const auto &g : games)
      {
        std::string title = g.second.title;
        if (!g.second.version.empty())
          title += " (" + g.second.version + ")";
        s_titles[g.first] = title;
      }
    }
    printf("[station] opening the shelf: %s%s%s, %zu known games\n", romDir.c_str(), s_nfsShare.empty() ? "" : " and ",
           s_nfsShare.c_str(), games.size());
    char path[1024] = {};
    const int picked = station_embedded_run(path, sizeof(path));
    printf("[station] %s%s\n", picked ? "picked " : "left the shelf", picked ? path : "");
    if (!picked)
      return false;
    *rom = path;
    if (rom->compare(0, 5, "/nfs/") == 0)
    {
      // on one of the shelf's NFS shares: copied into the ROMs folder through
      // the shelf's own NFS client, with the parent set beside it (clones)
      const std::string dir = rom->substr(0, rom->find_last_of('/'));
      const std::string file = rom->substr(rom->find_last_of('/') + 1);
      std::vector<std::string> files = { file };
      std::string base = file.size() > 4 ? file.substr(0, file.size() - 4) : file;
      for (char &c : base)
        c = (char)tolower((unsigned char)c);
      auto it = games.find(base);
      if (it != games.end() && !it->second.parent.empty())
        files.push_back(it->second.parent + ".zip");
      for (size_t i = 0; i < files.size(); i++)
      {
        struct Progress
        {
          std::string name;
          uint32_t last = 0;
        } progress = { files[i] };
        char why[512] = {};
        const std::string to = romDir + "/" + files[i];
        PS5Menu::ShowProgress("Copying from the NFS share", files[i], -1.0f);
        bool ok = station_embedded_copy((dir + "/" + files[i]).c_str(), to.c_str(),
          [](uint64_t done, uint64_t total, void *user) -> bool {
            Progress *p = (Progress *)user;
            uint32_t now = SDL_GetTicks();
            if (now - p->last < 50)
              return true;
            p->last = now;
            char line[256];
            snprintf(line, sizeof(line), "%s: %.1f of %.1f MB", p->name.c_str(), double(done) / 1048576.0,
                     double(total) / 1048576.0);
            return PS5Menu::ShowProgress("Copying from the NFS share", line, total ? float(double(done) / double(total)) : 0.0f);
          }, &progress, why, sizeof(why));
        if (!ok && i > 0 && strncmp(why, "not found", 9) == 0)
          continue;   // no parent set on the share: the game may not need it
        if (!ok)
        {
          *error = "Could not copy " + files[i] + " from the NFS share: " + why;
          rom->clear();
          return true;
        }
      }
      *rom = romDir + "/" + file;
      printf("[station] %s copied from the share to %s\n", file.c_str(), rom->c_str());
    }
    return true;
  }
}
