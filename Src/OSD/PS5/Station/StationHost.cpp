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
  typedef struct
  {
    char title[96];
    char set[96];
    char version[96];
    char maker[48];
    int year;
    int rank;
  } EmbedGame;
}

namespace
{
  std::string s_romDir;
  std::string s_nfsShare;                         // nfs://server/export/ROM folder, or ""
  // a game as the shelf shows it: one game for all its sets (its parent and
  // clones of the same title), its versions offered as it starts
  struct ShelfGame
  {
    std::string title, set, version, maker;
    int year = 0, rank = 0;
  };
  std::map<std::string, ShelfGame> s_titles;     // zip name (no .zip) -> its game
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

  bool embed_game_info(const char *path, EmbedGame *out)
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
    const ShelfGame &g = it->second;
    snprintf(out->title, sizeof(out->title), "%s", g.title.c_str());
    snprintf(out->set, sizeof(out->set), "%s", g.set.c_str());
    snprintf(out->version, sizeof(out->version), "%s", g.version.c_str());
    snprintf(out->maker, sizeof(out->maker), "%s", g.maker.c_str());
    out->year = g.year;
    out->rank = g.rank;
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
      // A game's sets: its parent and the clones with the parent's title
      // (Scud Race's, not Scud Race Plus's), in Games.xml's order, the parent
      // first. A clone of another name is a game of its own.
      std::map<std::string, int> next;   // set -> sets so far
      for (const auto &g : games)
      {
        ShelfGame s;
        s.title = g.second.title;
        s.version = g.second.version;
        s.maker = g.second.manufacturer;
        s.year = (int)g.second.year;
        const std::string &parent = g.second.parent;
        auto p = parent.empty() ? games.end() : games.find(parent);
        const bool sameAsParent = p != games.end() && p->second.title == g.second.title;
        s.set = (sameAsParent ? parent : g.first) + "|" + g.second.title;
        s.rank = sameAsParent ? 1 + next[s.set]++ : 0;
        s_titles[g.first] = s;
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
