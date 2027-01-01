/*
 * Supermodel PS5 port (Vulkan): StubStation's shelf inside Supermodel. See
 * StationHost.h. The Station's side is station.o (StubStation-PS5's
 * tools/build-embedded.sh, src/embed.h); this file is the host's: the screen
 * (PS5Vk), the ROM folder and the games' titles.
 */
#include "OSD/PS5/GameButtons.h"
#include "StationHost.h"
#include "GameAbout.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <strings.h>
#include <functional>
#include <cstring>
#include <mutex>
#include <atomic>
#include <memory>
#include <thread>
#include <cctype>
#include <vector>
#include <set>
#include <SDL.h>

#include "OSD/PS5/Vulkan/VkPresenter.h"
#include "OSD/PS5/PS5Gyro.h"
#include "OSD/PS5/PS5IniEdit.h"
#include "Util/NewConfig.h"
#include "OSD/FileSystemPath.h"
#include "Model3/NvramSettings.h"
#include "Model3/LinkedCabinets.h"
#include "GameLoader.h"
#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>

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
    const char *tab;
    const char *group;
    const char *name, *help;
    const char *const *labels;
    int count;
  } EmbedSetting;
  typedef struct
  {
    char title[96];
    char set[96];
    char version[96];
    char maker[48];
    int year;
    int rank;
    char board[32];
    char about[240];
    char controls[48];   // its cabinet's controls, English, maybe with a %d (buttons)
    int buttons;
    int players;         // how many play at once on one cabinet (0 unknown)
  } EmbedGame;
  typedef struct
  {
    const char *game_path;
    const uint8_t *frame;
    int width, height;
    bool save_states;
    bool (*save_state)(const char *path, void *user);
    bool (*load_state)(const char *path, void *user);
    void (*reset)(void *user);
    void *user;
    bool in_test;
    int (*button_count)(void *user);
    const char *(*button_name)(int index, void *user);
    int (*button_get)(int index, void *user);
    void (*button_set)(int index, int choice, void *user);
    void (*buttons_reset)(void *user);
    int game_x, game_y, game_w, game_h;
    int screens;
    void (*screens_set)(bool both, void *user);
    int (*button_choices)(int index, void *user);
    bool test_menu;
    void (*test_menu_set)(bool on, void *user);
  } EmbedMenu;
  enum
  {
    EMBED_MENU_RESUME,
    EMBED_MENU_QUIT,
    EMBED_MENU_COIN,
    EMBED_MENU_TEST,
    EMBED_MENU_LOADED,
  };
  int station_embedded_menu(const EmbedMenu *menu);
  typedef struct
  {
    char font_regular[512];
    char font_bold[512];
    uint32_t pill, text, focus;
  } EmbedLook;
  void station_embedded_look(EmbedLook *out);
  // the arcade Stations' loading screen (LindberghStation's) for a frame; weak: a shelf from before it has none, and
  // the menu's own progress screen shows instead
  void station_embedded_loading(const char *heading, float progress, const char *line, const char *warning,
                                const char *hint, bool moving) __attribute__((weak));
}

namespace
{
  std::string s_romDir;
  std::string s_nfsShare;                         // nfs://server/export/ROM folder, or ""
  std::string s_shelfPath;   // the path of the game picked last, as the shelf knows it
  bool s_settingsChanged;    // a host setting was changed (in the in-game menu)
  std::atomic<bool> s_copyBusy{ false };   // a copy from the NFS share is still running (given up on, waiting)
  // a game as the shelf shows it: one game for all its sets (its parent and
  // clones of the same title), its versions offered as it starts
  struct ShelfGame
  {
    std::string title, set, version, maker, board, about;
    int year = 0, rank = 0;
    const char *controls = "";
    int buttons = 0;
    int players = 0;   // how many play at once on one cabinet, as Supermodel's inputs for the game have them
  };
  std::map<std::string, ShelfGame> s_titles;     // zip name (no .zip) -> its game
  std::mutex s_titlesLock;                        // the shelf scans on a thread of its own

  // Supermodel's settings in the shelf's Settings: those of its menu's
  // Settings and Options pages (PS5Menu.cpp's SettingsRows), but its 3D test
  // and debug rows, saved the same way: Supermodel.ini's [ Global ] and the
  // running configuration
  Util::Config::Node *s_config = nullptr;
  std::string s_iniPath;

  enum class Kind { Bool, Choice, HelpTime, FrameRate, VideoOut, Volume, Crosshairs, Aim, Source, StartIn, ClearNVRAM, ApplyNvram, GunTips };
  struct HostSetting
  {
    const char *tab, *group, *name, *help, *key;
    Kind kind;
    const char *const *labels;
    int count;
    int first;   // Choice: the value of the first label
    const int *values = nullptr;   // Choice: each label's value, where they don't count up from first

    int Value(int label) const { return values ? values[label] : label + first; }
    int Label(int value) const
    {
      if (!values)
        return value - first;
      for (int i = 0; i < count; i++)
        if (values[i] == value)
          return i;
      return 0;
    }
  };

  const char *const OFF_ON[] = { "Off", "On" };
  const char *const SURE[] = { "Sure" };     // an action done with {Cross} twice
  const char *const APPLY[] = { "Apply" };   // an action done with {Cross}
  const char *const HELP_TIMES[] = { "Off", "3 seconds", "5 seconds", "10 seconds", "15 seconds" };
  const int HELP_SECONDS[] = { 0, 3, 5, 10, 15 };
  const char *const COUNTRIES[] = { "Each game's own", "USA", "Export (world)", "Japan", "Australia", "Korea" };
  const char *const SUPERSAMPLING[] = { "Off (1080p)", "2x (4K)", "3x", "4x" };
  const char *const UPSCALING[] = { "Sharp pixels", "Biquintic", "Bilinear", "Bicubic" };
  const char *const CRT[] = { "Off", "ARI/D93 (Japan)", "PVM 20M2U/D93", "BT601 525/D93", "BT601 525/D65 (US)", "BT601 625/D65 (Europe)" };
  const char *const FRAME_RATES[] = { "57.524 Hz (arcade)", "60 Hz" };
  const char *const VIDEO_OUTS[] = { "60 Hz", "120 Hz (VRR)" };
  const char *const CROSSHAIRS[] = { "Off", "Player 1", "Player 2", "Players 1 and 2" };
  const char *const AIMS[] = { "Motion (L3: centre)", "Left stick" };
  const char *const SOURCES[] = { "PS5 and NFS share", "PS5 only", "NFS share only" };
  const char *const SOURCE_KEYS[] = { "both", "local", "nfs" };
  const char *const LINKED[] = { "Off", "Auto", "2 players", "3 players", "4 players" };
  const int LINKED_VALUES[] = { 1, 0, 2, 3, 4 };
  const char *const TRIGGER_FEELS[] = { "Off", "Automatic", "Click", "Light click", "Firm", "Buzz" };
  const char *const START_IN[] = { "Shelf", "Game list" };
  const char *const VOLUMES[] = { "0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%",
                                  "110%", "120%", "130%", "140%", "150%", "160%", "170%", "180%", "190%", "200%" };
#define N(a) int(sizeof(a) / sizeof(a[0]))

  const HostSetting SETTINGS[] = {
    { "Display", "Picture", "Widescreen (3D)", "The 3D scene drawn wider than the arcade's 4:3, to fill a 16:9 screen. Some games show what's off their screen at the sides.", "WideScreen", Kind::Bool, OFF_ON, 2, 0 },
    { "Display", nullptr, "Wide background (2D)", "The 2D background layers drawn wider too, with Widescreen.", "WideBackground", Kind::Bool, OFF_ON, 2, 0 },
    { "Display", nullptr, "Stretch to fill screen", "The picture stretched to the whole screen, out of its shape.", "Stretch", Kind::Bool, OFF_ON, 2, 0 },
    { "Display", "Quality", "Supersampling", "The 3D drawn at a higher resolution and scaled down: smoother edges, at more of the GPU's time.", "Supersampling", Kind::Choice, SUPERSAMPLING, N(SUPERSAMPLING), 1 },
    { "Display", nullptr, "2D upscaling", "How the 2D layers (backgrounds, text) are scaled up to the screen.", "UpscaleMode", Kind::Choice, UPSCALING, N(UPSCALING), 0 },
    { "Display", nullptr, "CRT colours", "The colours of an arcade monitor of the time.", "CRTcolors", Kind::Choice, CRT, N(CRT), 0 },
    { "Display", "Timing", "Frame rate", "The arcade's own 57.524 Hz, or 60 Hz. Used from the next game start.", "RefreshRate", Kind::FrameRate, FRAME_RATES, 2, 0 },
    { "Display", nullptr, "Video output", "60 Hz, or 120 Hz with VRR on a TV that has it. Used after restarting Supermodel.", "VideoOutRate", Kind::VideoOut, VIDEO_OUTS, 2, 0 },
    { "Display", nullptr, "Show frame rate", "The frame rate in a corner while a game plays.", "ShowFrameRate", Kind::Bool, OFF_ON, 2, 0 },
    { "Controls", "Game menu", "Help when a game starts", "The buttons, shown at the bottom left as each game starts: L3 + R3 held for the menu, the touchpad for a coin, Options for Start, and D-pad up and down for Test and Service when Enable Test Menu is on. How long it stays, or Off.", "GameHelpTime", Kind::HelpTime, HELP_TIMES, N(HELP_TIMES), 0 },
    { "Controls", "Linked cabinets", "Split screen", "2 to 4 linked cabinets, one controller each: 2 side by side, 3 or 4 in the corners of the screen. Auto: as many players as controllers connected when the game starts. For Daytona USA, Sega Rally, Manx TT, Motor Raid, Indy 500, Touring Car, Over Rev, Super GT 24h, Virtual-On (3 or 4 players: two duels), Daytona USA 2, Scud Race, Sega Rally 2, Le Mans 24, Dirt Devils, Harley-Davidson, Ski Champ, Spikeout, Spikeout Final Edition, Virtual On 2, Virtua Racing, Virtua Formula, Wing War (3 or 4 players: two duels), F1 Super Lap, Rad Rally, OutRunners and Stadium Cross (2 players), and most of their other versions. Each player puts in a coin (the touchpad) and presses Options to join in. No save states. Used from the next game start, or Reset in the game menu, which starts the game again.", "LinkedPlayers", Kind::Choice, LINKED, N(LINKED), 0, LINKED_VALUES },
    { "Controls", "NVRAM", "Region", "The country set in the games that keep it in their NVRAM (Model 3: Daytona USA 2, Scud Race, Sega Rally 2, Virtua Striker 2 and others). A game without that country keeps its own.", "NvramCountry", Kind::Choice, COUNTRIES, N(COUNTRIES), 0 },
    { "Controls", nullptr, "Standalone cabinet", "The games that keep a link setting (Daytona USA 2, Scud Race, Sega Rally 2, Le Mans 24, Spikeout, Harley-Davidson, Ski Champ, Dirt Devils, Virtual On 2) set to run on their own, not linked to other cabinets. Off: each game keeps its own.", "NvramStandalone", Kind::Bool, OFF_ON, 2, 0 },
    { "Controls", nullptr, "Drink", "Virtua Fighter 2 and 3's DRINK set to OK (Shun Di's drinking, NG outside Japan). Off: each game keeps its own.", "NvramDrink", Kind::Bool, OFF_ON, 2, 0 },
    { "Controls", nullptr, "Nude", "Virtua Fighter 3's NUDE set to OK (NG outside Japan). Off: each game keeps its own.", "NvramNude", Kind::Bool, OFF_ON, 2, 0 },
    { "Controls", nullptr, "Apply to all games NVRAM now", "Writes the Region and the settings above into every game's NVRAM there is now. They are also written as each game starts, so a game without NVRAM yet gets them on its first load. The game's other settings and high scores are kept.", "", Kind::ApplyNvram, APPLY, 1, 0 },
    { "Controls", nullptr, "Clear all NVRAM", "Deletes every game's saved settings and high scores (the NVRAM folder): each game starts as new, set up again by its own first start. {Cross}, then {Cross} again to be sure.", "", Kind::ClearNVRAM, SURE, 1, 0 },
    { "Controls", "Flight sticks", "Invert stick up and down", "The stick's up and down turned over in the flight and aiming games (Star Wars Arcade, Wing War, Sky Target, Air Rescue, Star Wars Trilogy, NetMerc, Wave Runner). Used from the next game start. A game's own Invert up/down in the in-game menu's Buttons comes first.", "InvertStickY", Kind::Bool, OFF_ON, 2, 0 },
    { "Controls", "Force feedback", "Vibration", "The controller's motors driven by the force feedback of the games with a drive board: the wheel's pull in the racers (Daytona USA, Sega Rally, Indy 500, Touring Car, Over Rev, Super GT 24h, Daytona USA 2, Scud Race, Sega Rally 2, Le Mans 24, Dirt Devils, Emergency Call Ambulance, when the zip has the drive board ROM), Star Wars Trilogy's stick and the ski games. Used from the next game start.", "ForceFeedback", Kind::Bool, OFF_ON, 2, 0 },
    { "Controls", nullptr, "Trigger effects", "The adaptive triggers. Automatic: {L2} and {R2} firm up like a brake and a gas pedal in the driving games, and click like a gun's trigger in the light gun games. Off: no effect. The others give {L2} and {R2} that feel in every game.", "TriggerEffects", Kind::Choice, TRIGGER_FEELS, N(TRIGGER_FEELS), 0 },
    { "Controls", "Light guns", "Show gun calibration tips again", "The note on how to set up the guns in the test menu, shown the first time Behind Enemy Lines, L.A. Machineguns or The Lost World starts. {Cross} to show it again at the next start of each.", "", Kind::GunTips, APPLY, 1, 0 },
    { "Controls", nullptr, "Crosshairs", "Whose aim is shown in the gun games.", "Crosshairs", Kind::Crosshairs, CROSSHAIRS, N(CROSSHAIRS), 0 },
    { "Controls", nullptr, "Aim with", "The light guns and Star Wars Trilogy's flight stick: the controller's motion sensor (point it at the screen; L3 centres the aim), or the left stick.", "GunAim", Kind::Aim, AIMS, 2, 0 },
    { "Sound", "Supermodel", "Sound volume", "The games' sound effects.", "SoundVolume", Kind::Volume, VOLUMES, N(VOLUMES), 0 },
    { "Library", "Supermodel", "Hide games that don't work", "On by default. Leaves off the shelf the games that don't play in Supermodel yet: Power Sled (it waits for its other cabinets), NetMerc, Wing War's R360 set and Royal Ascot II (the main unit of a horse racing machine whose player terminals aren't emulated).", "HideNotWorking", Kind::Bool, OFF_ON, 2, 0 },
    { "Sound", nullptr, "Music volume", "The music of the games with an MPEG board.", "MusicVolume", Kind::Volume, VOLUMES, N(VOLUMES), 0 },
  };

  // The sets that don't play in Supermodel yet, off the shelf while Hide
  // games that don't work is on: Power Sled (every unit waits on its
  // network for the other cabinets: "RELAY: NG"), NetMerc, and Wing War's R360 set (the motion cabinet's)
  const char *const NOT_WORKING[] = { "powsled", "powsledr", "powsledm", "netmerc", "wingwar360", "rascot2" };
  bool s_gamesChanged = false;   // the shelf's games are listed again (embed_games_changed)

  bool HiddenAsNotWorking(const std::string &set)
  {
    if (!s_config || !(*s_config)["HideNotWorking"].ValueAs<bool>())
      return false;
    for (const char *n : NOT_WORKING)
      if (!strcasecmp(set.c_str(), n))
        return true;
    return false;
  }

  // A title without what tells one cabinet or version from another: a
  // version in brackets, and a cabinet after " - " (Twin, DX, Twin/DX, Relay)
  std::string BaseTitle(std::string t)
  {
    auto trim = [&]() { while (!t.empty() && t.back() == ' ') t.pop_back(); };
    trim();
    if (!t.empty() && t.back() == ')')
    {
      size_t open = t.rfind(" (");
      if (open != std::string::npos && open > 0)
        t.resize(open);
    }
    trim();
    static const char *const cabinets[] = { "Twin/DX", "DX/Twin", "Twin", "DX", "Deluxe", "Relay" };
    for (const char *c : cabinets)
    {
      const std::string tail = std::string(" - ") + c;
      if (t.size() > tail.size() && t.compare(t.size() - tail.size(), tail.size(), tail) == 0)
      {
        t.resize(t.size() - tail.size());
        break;
      }
    }
    trim();
    // later editions of a game, under it on the shelf (Spikeout's Final Edition)
    // (Virtua Striker 2 '98, '99 and '99.1 under Virtua Striker 2)
    static const char *const editions[] = { " Final Edition", " '98", " '99.1", " '99" };
    for (const char *e : editions)
    {
      const size_t n = strlen(e);
      if (t.size() > n && t.compare(t.size() - n, n, e) == 0)
      {
        t.resize(t.size() - n);
        break;
      }
    }
    trim();
    return t;
  }

  std::string Lower(const std::string &s)
  {
    std::string out;
    for (char c : s)
      out += (char)tolower((unsigned char)c);
    return out;
  }

  // A title ending in a year edition: Virtua Striker 2 '98, '99, '99.1
  bool IsYearEdition(const std::string &title)
  {
    const size_t q = title.rfind(" '9");
    return q != std::string::npos && title.find(' ', q + 1) == std::string::npos;
  }

  template <typename Find>
  bool HasYearEditions(const std::map<std::string, Game> &games, const std::string &root, Find &find)
  {
    for (const auto &g : games)
      if (IsYearEdition(g.second.title) && find(g.first) == root)
        return true;
    return false;
  }

  // The place of a set's edition among its game's: by year, then by title ('99 before '99.1)
  template <typename Find>
  int EditionIndex(const std::map<std::string, Game> &games, const std::string &root, Find &find, const Game &set)
  {
    std::set<std::pair<unsigned, std::string>> editions;
    for (const auto &g : games)
      if (find(g.first) == root)
        editions.insert({ g.second.year, g.second.title });
    int index = 0;
    for (const auto &e : editions)
    {
      if (e.first == set.year && e.second == set.title)
        return index;
      index++;
    }
    return 0;
  }

  // How many play at once, for the shelf's "Players" pill: two when the game has a second player's
  // controls in Games.xml (a joystick, a gun or the Star Wars Arcade gunner's stick), else one. A game that links on a
  // split screen: as many as that takes.
  int Players(const Game &g)
  {
    if (const unsigned linked = LinkedCabinets::MaxPlayers(g))
      return int(linked);
    const uint32_t second = Game::INPUT_JOYSTICK2 | Game::INPUT_GUN2 | Game::INPUT_ANALOG_GUN2 | Game::INPUT_ANALOG_JOYSTICK2;
    return (g.inputs & second) ? 2 : 1;
  }

  // The cabinet's controls, for the shelf's line under the title: from the
  // game's inputs in Games.xml (and GameButtons.h's buttons the game reads),
  // English (the shelf translates it); "%d" is the number of buttons
  const char *Controls(const Game &g, int *buttons)
  {
    *buttons = 0;
    auto is = [&](const char *names) {
      return PS5GameButtons::ListHas(names, g.name) || PS5GameButtons::ListHas(names, g.parent);
    };
    const uint32_t in = g.inputs;
    if (is("sonic sonicp"))
      return "Trackball";
    if (is("topskatr topskatru topskatruo topskatrj"))
      return "Skateboard";
    if (is("waverunr manxtt manxttc motoraid motoraiddx harley harleyb scross scrossa scrossu powsled powsledr powsledm segawski"))
      return "Handlebars";
    if (in & Game::INPUT_FISHING)
      return "Fishing rod";
    if (in & Game::INPUT_ANALOG_GUN1)
      return "Analog gun";
    if (in & Game::INPUT_GUN1)
      return "Light gun";
    if (in & Game::INPUT_TWIN_JOYSTICKS)
      return "Twin sticks";
    if (in & Game::INPUT_SKI)
      return "Skis";
    if (in & Game::INPUT_MAGTRUCK)
      return "Lever";
    if (in & Game::INPUT_VEHICLE)
      return "Steering wheel";
    if (in & Game::INPUT_ANALOG_JOYSTICK)
      return in & Game::INPUT_THROTTLE ? "Flight stick and throttle" : "Flight stick";
    if (in & Game::INPUT_SPIKEOUT)
      *buttons = 4;   // Shift, Beat, Charge, Jump
    else if (in & Game::INPUT_SOCCER)
      *buttons = 3;   // Short Pass, Long Pass, Shoot
    else if (in & Game::INPUT_FIGHTING)
    {
      // Punch, Kick, Guard and Escape, less those the game doesn't read
      for (const char *id : { "Punch", "Kick", "Guard", "Escape" })
      {
        std::string name;
        const char *n = PS5GameButtons::Name(g.name, g.parent, id, name);
        if (!n || *n)
          (*buttons)++;
      }
    }
    else if (in & Game::INPUT_JOYSTICK1)
      *buttons = 2;
    else
      return "";
    return *buttons == 1 ? "Joystick, 1 button" : "Joystick, %d buttons";
  }

  // One game on the shelf for each of the arcade's games: a parent set and
  // its clones (Virtua Racing's Virtua Formula, Daytona USA's Special
  // Edition, Scud Race's Plus, Virtua Fighter 3's Team Battle, Get Bass
  // under Sega Bass Fishing), and sets of the same title (Star Wars Arcade's
  // US and Japan sets, Virtual-On's Twin and Relay cabinets). Named after the
  // main set's title without its cabinet; each set's label says what tells it
  // apart: its own title's difference, then its version.
  void GroupGames(const std::map<std::string, Game> &games)
  {
    std::map<std::string, std::string> up;   // union-find over set names
    std::function<std::string(const std::string &)> find = [&](const std::string &n) -> std::string {
      auto it = up.find(n);
      if (it == up.end() || it->second == n)
        return n;
      return it->second = find(it->second);
    };
    auto join = [&](const std::string &a, const std::string &b) {
      std::string ra = find(a), rb = find(b);
      if (ra != rb)
        up[rb] = ra;
    };
    std::map<std::string, std::string> byTitle;   // base title -> a set of it
    for (const auto &g : games)
    {
      up.emplace(g.first, g.first);
      if (!g.second.parent.empty() && games.count(g.second.parent))
        join(g.second.parent, g.first);
      const std::string key = Lower(BaseTitle(g.second.title));
      auto t = byTitle.find(key);
      if (t == byTitle.end())
        byTitle[key] = g.first;
      else
        join(t->second, g.first);
    }
    // games kept under another of the same series (Rad Rally, the sequel, under Rad Mobile;
    // Hanguk Pro Yagu 98, Korea's Dynamite Baseball '97, under it)
    static const char *const under[][2] = { { "radr", "radm" }, { "hpyagu98", "dynabb97" } };
    for (const auto &u : under)
      if (games.count(u[0]) && games.count(u[1]))
        join(u[1], u[0]);
    std::set<std::string> series;   // those games' roots: their games in release order, as yearly editions
    for (const auto &u : under)
      if (games.count(u[1]))
        series.insert(find(u[1]));
    // each group's main set: a parent set (no parent of its own), the first by name
    std::map<std::string, std::string> main;   // root -> main set
    for (const auto &g : games)
    {
      const std::string r = find(g.first);
      auto m = main.find(r);
      const bool parentless = g.second.parent.empty();
      // (among parent sets, one titled the group's own title first: Spikeout over its Final Edition)
      const bool plain = BaseTitle(g.second.title) == g.second.title;
      if (m == main.end() || (parentless && !games.at(m->second).parent.empty()) ||
          (parentless && plain && games.at(m->second).parent.empty() &&
           BaseTitle(games.at(m->second).title) != games.at(m->second).title))
        main[r] = g.first;
    }
    // the set that heads its game whatever the data says: Power Sled's main unit, the only one that plays alone (the
    // slave waits for it on the network), and Rad Mobile's USA set over
    // the rest of its series
    for (const char *preferred : { "powsledm", "radmu" })
      if (games.count(preferred))
        main[find(preferred)] = preferred;
    for (const auto &g : games)
    {
      const std::string r = find(g.first);
      const Game &head = games.at(main[r]);
      const std::string title = BaseTitle(head.title);
      ShelfGame s;
      s.title = title;
      s.set = r;
      s.maker = g.second.manufacturer;
      s.year = (int)g.second.year;
      s.board = Game::SteppingName(g.second.stepping);
      if (Game::IsPro1000Stepping(g.second.stepping))
        s.board = "Real3D " + s.board;
      else if (s.board == "Unknown")
        s.board.clear();
      s.controls = Controls(g.second, &s.buttons);
      s.players = Players(g.second);
      s.about = PS5Station::GameAbout(g.second.title);
      if (s.about.empty())
        s.about = PS5Station::GameAbout(title);
      s.rank = g.first == main[r] ? 0 : g.second.parent.empty() ? 1 : 2;
      // a game's yearly editions or sequels in release order (Virtua Striker 2, '98, '99, '99.1; Rad Mobile, Rad
      // Rally), each with its USA set first
      if (HasYearEditions(games, r, find) || series.count(r))
        s.rank += 30 * EditionIndex(games, r, find, g.second);
      // the set the shelf starts, of those on hand: a USA one, then an export
      // or world one, then Japan's (and the other markets'); prototypes and
      // hacks last
      {
        const std::string v = Lower(g.second.version + " " + g.second.title);
        auto has = [&](const char *w) {
          // a whole word: "us" is not in "bonus"
          const std::string word(w);
          for (size_t at = v.find(word); at != std::string::npos; at = v.find(word, at + 1))
          {
            const bool startOk = at == 0 || !isalnum((unsigned char)v[at - 1]);
            const bool endOk = at + word.size() >= v.size() || !isalnum((unsigned char)v[at + word.size()]);
            if (startOk && endOk)
              return true;
          }
          return false;
        };
        int market = 1;
        if (has("us") || has("usa"))
          market = 0;
        else if (has("japan") || has("asia") || has("korea") || has("taiwan") || has("hong kong"))
          market = 2;
        const bool odd = g.first != main[r] && (has("prototype") || has("hack") || has("location test") || has("bootleg"));
        s.rank += market * 3 + (odd ? 9 : 0);
      }
      // the label: what this set's title adds ("Relay", "Plus", "Team Battle"), or its whole title, then the version
      std::string own = g.second.title, extra;
      if (own != title)
      {
        extra = own;
        if (own.compare(0, title.size(), title) == 0)
        {
          extra = own.substr(title.size());
          while (!extra.empty() && (extra[0] == ' ' || extra[0] == '-' || extra[0] == ':'))
            extra.erase(0, 1);
        }
      }
      s.version = extra.empty() ? g.second.version
                  : g.second.version.empty() ? extra : extra + ", " + g.second.version;
      s_titles[g.first] = s;
    }
  }

  // the known games, for the NVRAM tools: a copy, as the game loader Run was given is gone once the shelf has
  // picked (the tools are in the in-game menu's Settings too)
  std::map<std::string, Game> s_gamesCopy;
  const std::map<std::string, Game> *s_games = nullptr;

  // The games copied from an NFS share for one game's play: <data>/cache/nfs-games, emptied as the shelf opens
  std::string NfsCopyDir()
  {
    std::string root = s_romDir;
    while (!root.empty() && root.back() == '/')
      root.pop_back();
    root = root.substr(0, root.find_last_of('/'));   // ROMs' parent: /data/supermodel
    return root + "/cache/nfs-games";
  }

  void EmptyNfsCopyDir()
  {
    const std::string dir = NfsCopyDir();
    int removed = 0;
    if (DIR *d = opendir(dir.c_str()))
    {
      while (dirent *e = readdir(d))
        if (e->d_name[0] != '.' && remove((dir + "/" + e->d_name).c_str()) == 0)
          removed++;
      closedir(d);
    }
    if (removed)
      printf("[station] %d games copied from the NFS share for the last game removed from %s\n", removed, dir.c_str());
  }

  bool CopyLocalFile(const std::string &from, const std::string &to)
  {
    FILE *in = fopen(from.c_str(), "rb");
    if (!in)
      return false;
    FILE *out = fopen(to.c_str(), "wb");
    bool ok = out != nullptr;
    static char buf[1 << 20];
    for (size_t n; ok && (n = fread(buf, 1, sizeof(buf), in)) > 0;)
      ok = fwrite(buf, 1, n, out) == n;
    fclose(in);
    if (out && fclose(out) != 0)
      ok = false;
    if (!ok)
      remove(to.c_str());
    return ok;
  }

  // Clear all NVRAM: every .nv file in the NVRAM folder
  const char *ClearNVRAM()
  {
    static char note[96];
    const std::string dir = FileSystemPath::GetPath(FileSystemPath::NVRAM);
    int removed = 0, failed = 0;
    if (DIR *d = opendir(dir.c_str()))
    {
      while (dirent *e = readdir(d))
      {
        const std::string name = e->d_name;
        if (name.size() > 3 && name.compare(name.size() - 3, 3, ".nv") == 0)
          (remove((dir + name).c_str()) == 0 ? removed : failed)++;
      }
      closedir(d);
    }
    printf("[station] Clear all NVRAM: %d files removed from %s%s\n", removed, dir.c_str(), failed ? " (some could not be)" : "");
    snprintf(note, sizeof(note), failed ? "NVRAM cleared: %d files (%d could not be)" : "NVRAM cleared: %d files", removed, failed);
    return note;
  }

  // The NVRAM settings (Region, Standalone cabinet, Drink, Nude) written
  // straight into each covered game's NVRAM file: Model 3's EEPROM and
  // backup RAM blocks, Model 2's backup RAM. Only those values; the rest of
  // each file is kept
  const char *ApplyToSavedNvram()
  {
    static const char *const keys[] = { nullptr, "usa", "export", "japan", "australia", "korea" };
    if (!s_games || !s_config)
      return nullptr;
    Util::Config::Node &cfg = *s_config;
    NvramSettings::Choices choices;
    const int pick = cfg["NvramCountry"].ValueAs<int>();
    choices.country = pick > 0 && pick < int(sizeof(keys) / sizeof(keys[0])) ? keys[pick] : nullptr;
    choices.standalone = cfg["NvramStandalone"].ValueAs<bool>();
    choices.drink = cfg["NvramDrink"].ValueAs<bool>();
    choices.nude = cfg["NvramNude"].ValueAs<bool>();
    if (!choices.country && !choices.standalone && !choices.drink && !choices.nude)
      return "Nothing to apply: Region is each game's own and the settings are off";
    const std::string dir = FileSystemPath::GetPath(FileSystemPath::NVRAM);
    int saved = 0, changed = 0, failed = 0;   // the covered games with an NVRAM file; set now; left unset
    for (const auto &g : *s_games)
    {
      const bool model3 = g.second.platform == Game::PLATFORM_MODEL3;
      if (!model3 && g.second.platform != Game::PLATFORM_MODEL2)
        continue;
      NvramSettings::Selection selection;
      if (!NvramSettings::SelectionFor(g.second, choices, selection))
        continue;
      const std::string path = dir + g.first + ".nv";
      FILE *f = fopen(path.c_str(), "rb");
      if (!f)
        continue;
      saved++;
      std::vector<uint8_t> file;
      uint8_t buf[65536];
      for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;)
        file.insert(file.end(), buf, buf + n);
      fclose(f);
      // the blocks: length, name and comment lengths, name, comment, data
      size_t eeprom = 0, backup = 0;
      for (size_t at = 0; at + 12 <= file.size();)
      {
        uint32_t len, nameLen, commentLen;
        memcpy(&len, &file[at], 4);
        memcpy(&nameLen, &file[at + 4], 4);
        memcpy(&commentLen, &file[at + 8], 4);
        if (len < 12 || at + len > file.size() || 12 + size_t(nameLen) + commentLen > len)
          break;
        const std::string name((const char *)&file[at + 12], nameLen ? nameLen - 1 : 0);
        const size_t data = at + 12 + nameLen + commentLen;
        if (model3 && name == "93C46" && data + 128 <= at + len)
          eeprom = data;
        else if (model3 && name == "Backup RAM" && data + 0x20000 <= at + len)
          backup = data;
        else if (!model3 && name == "Model 2 NVRAM" && data + 0x4000 <= at + len)
          backup = data;
        at += len;
      }
      if ((model3 && !eeprom) || !backup)
      {
        failed++;
        printf("[station] Apply NVRAM: %s's NVRAM file has no settings block\n", g.first.c_str());
        continue;
      }
      uint16_t words[64];
      if (model3)
        memcpy(words, &file[eeprom], sizeof(words));
      const NvramSettings::ApplyResult result = model3
        ? NvramSettings::Apply(g.second, words, &file[backup], 0x20000, selection)
        : NvramSettings::ApplyModel2(g.second, &file[backup], 0x4000, selection);
      if (result == NvramSettings::ApplyResult::Unchanged)
        continue;   // already so
      if (result != NvramSettings::ApplyResult::Changed)
      {
        failed++;
        printf("[station] Apply NVRAM: %s's settings could not be read\n", g.first.c_str());
        continue;
      }
      if (model3)
        memcpy(&file[eeprom], words, sizeof(words));
      FILE *out = fopen(path.c_str(), "wb");
      bool ok = out != nullptr;
      if (out)
      {
        ok = fwrite(file.data(), 1, file.size(), out) == file.size();
        ok = fclose(out) == 0 && ok;
      }
      if (ok)
        changed++;
      else
        failed++;
      printf("[station] Apply NVRAM: %s %s\n", g.first.c_str(), ok ? "set" : "could not be saved");
    }
    printf("[station] Apply NVRAM: %d games with NVRAM, %d changed, %d not\n", saved, changed, failed);
    if (!saved)
      return "No game has NVRAM yet: each game gets these settings as it starts";
    if (failed)
      return "Some games' NVRAM could not be set (the log names them)";
    return "NVRAM settings applied to every game's NVRAM";
  }

  void SaveSetting(const char *key, const std::string &value)
  {
    if (!PS5Ini::SetGlobal(s_iniPath, { { key, value } }))
      printf("[station] could not save %s to Supermodel.ini\n", key);
  }

  // Per-game settings: the picture, sound and controls settings a game can
  // have its own of (the shelf's "This game"), kept in Config/GameSettings.ini
  // under the game's section (its parent set's, for all its versions): a file
  // of its own, so that a new Supermodel.ini keeps them. Laid over the
  // settings for all games as the game starts (ApplyGameSettings).
  const char *const PER_GAME[] = { "WideScreen", "WideBackground", "Stretch", "Supersampling", "UpscaleMode", "CRTcolors",
                                   "RefreshRate", "ShowFrameRate", "InvertStickY", "ForceFeedback", "Crosshairs", "GunAim",
                                   "SoundVolume", "MusicVolume" };

  bool PerGame(const HostSetting &h)
  {
    for (const char *k : PER_GAME)
      if (!strcmp(h.key, k))
        return true;
    return false;
  }

  std::string GameSettingsPath()
  {
    return FileSystemPath::GetPath(FileSystemPath::Config) + "GameSettings.ini";
  }

  // A game's section: its parent set's (one for all its versions, as the
  // shelf's entry), from a zip's path or a set's name
  std::string FamilyOf(const std::string &set, const std::string &parent)
  {
    return parent.empty() ? set : parent;
  }

  std::string FamilyOfPath(const char *path)
  {
    const char *name = strrchr(path, '/');
    std::string set(name ? name + 1 : path);
    if (set.size() > 4 && strcasecmp(set.c_str() + set.size() - 4, ".zip") == 0)
      set.resize(set.size() - 4);
    for (char &c : set)
      c = (char)tolower((unsigned char)c);
    if (s_games)
    {
      auto it = s_games->find(set);
      if (it != s_games->end())
        return FamilyOf(it->second.name, it->second.parent);
    }
    return set;
  }

  // A setting's value (its label's index) as Supermodel.ini keeps it, and back
  std::string SettingText(const HostSetting &h, int value)
  {
    switch (h.kind)
    {
    case Kind::Bool: return value ? "1" : "0";
    case Kind::Choice: return std::to_string(h.Value(value));
    case Kind::FrameRate: return value ? "60" : "57.524";
    case Kind::Volume: return std::to_string(value * 10);
    case Kind::Crosshairs: return std::to_string(value);
    case Kind::Aim: return value == 0 ? "motion" : "stick";
    default: return std::string();
    }
  }

  int SettingValue(const HostSetting &h, const std::string &text)
  {
    int v = 0;
    switch (h.kind)
    {
    case Kind::Bool: v = (text == "1" || !strcasecmp(text.c_str(), "true")) ? 1 : 0; break;
    case Kind::Choice: v = h.Label(atoi(text.c_str())); break;
    case Kind::FrameRate: v = atof(text.c_str()) < 59.0 ? 0 : 1; break;
    case Kind::Volume: v = (atoi(text.c_str()) + 5) / 10; break;
    case Kind::Crosshairs: v = atoi(text.c_str()) & 3; break;
    case Kind::Aim: v = text == "stick" ? 1 : 0; break;
    default: break;
    }
    return v < 0 ? 0 : v >= h.count ? h.count - 1 : v;
  }

  // A per-game setting's value in the running configuration, and set there
  int LiveValue(Util::Config::Node &cfg, const HostSetting &h, const std::string &iniPath)
  {
    switch (h.kind)
    {
    case Kind::Bool: return cfg[h.key].ValueAs<bool>() ? 1 : 0;
    case Kind::Choice: return h.Label(cfg[h.key].ValueAs<int>());
    case Kind::FrameRate: return cfg[h.key].ValueAs<float>() < 59.0f ? 0 : 1;
    case Kind::Volume: return (cfg[h.key].ValueAs<int>() + 5) / 10;
    case Kind::Crosshairs: return cfg[h.key].ValueAs<int>() & 3;
    case Kind::Aim: return PS5Gyro::Motion(iniPath) ? 0 : 1;
    default: return 0;
    }
  }

  void SetLive(Util::Config::Node &cfg, const HostSetting &h, int value)
  {
    switch (h.kind)
    {
    case Kind::Bool: cfg.Get(h.key).SetValue(value != 0); break;
    case Kind::Choice: cfg.Get(h.key).SetValue(h.Value(value)); break;
    case Kind::FrameRate: cfg.Get(h.key).SetValue(value ? 60.0f : 57.524f); break;
    case Kind::Volume: cfg.Get(h.key).SetValue(value * 10); break;
    case Kind::Crosshairs: cfg.Get(h.key).SetValue(value); break;
    case Kind::Aim: PS5Gyro::SetMotion(value == 0); break;
    default: break;
    }
  }

  // The game playing (its section; "" before the first), and the settings
  // for all games of those it has its own of (index in SETTINGS: value),
  // which "All games" shows and changes while the game's own are in force
  std::string s_runFamily;
  std::map<int, int> s_allGames;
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

  bool embed_games_changed(void)
  {
    const bool changed = s_gamesChanged;
    s_gamesChanged = false;
    return changed;
  }

  const char *embed_nfs_share(void)
  {
    return s_nfsShare.c_str();
  }

  int embed_setting_count(void)
  {
    return N(SETTINGS);
  }

  bool embed_setting(int index, EmbedSetting *out)
  {
    if (index < 0 || index >= N(SETTINGS))
      return false;
    const HostSetting &h = SETTINGS[index];
    out->tab = h.tab;
    out->group = h.group;
    out->name = h.name;
    out->help = h.help;
    out->labels = h.labels;
    out->count = h.count;
    return true;
  }

  int embed_setting_get(int index)
  {
    if (index < 0 || index >= N(SETTINGS) || !s_config)
      return 0;
    const HostSetting &h = SETTINGS[index];
    Util::Config::Node &cfg = *s_config;
    auto all = s_allGames.find(index);
    if (all != s_allGames.end())
      return all->second;   // the running game has its own: the one for all games
    switch (h.kind)
    {
    case Kind::Bool: return cfg[h.key].ValueAs<bool>() ? 1 : 0;
    case Kind::Choice: return h.Label(cfg[h.key].ValueAs<int>());
    case Kind::HelpTime:
    {
      const int s = cfg[h.key].ValueAs<int>();
      for (int i = 0; i < N(HELP_SECONDS); i++)
        if (HELP_SECONDS[i] == s)
          return i;
      return 2;
    }
    case Kind::FrameRate: return cfg[h.key].ValueAs<float>() < 59.0f ? 0 : 1;
    case Kind::VideoOut: return PS5Ini::GetGlobal(s_iniPath, h.key) == "120" ? 1 : 0;
    case Kind::Volume: return (cfg[h.key].ValueAs<int>() + 5) / 10;
    case Kind::Crosshairs: return cfg[h.key].ValueAs<int>() & 3;
    case Kind::Aim: return PS5Gyro::Motion(s_iniPath) ? 0 : 1;
    case Kind::Source:
    {
      const std::string v = PS5Ini::GetGlobal(s_iniPath, h.key);
      return v == "local" ? 1 : v == "nfs" ? 2 : 0;
    }
    case Kind::StartIn: return PS5Ini::GetGlobal(s_iniPath, h.key) == "list" ? 1 : 0;
    case Kind::ClearNVRAM:
    case Kind::ApplyNvram: return 0;
    case Kind::GunTips: return 0;
    }
    return 0;
  }

  const char *embed_setting_set(int index, int value)
  {
    if (index < 0 || index >= N(SETTINGS) || !s_config || value < 0 || value >= SETTINGS[index].count)
      return nullptr;
    const HostSetting &h = SETTINGS[index];
    Util::Config::Node &cfg = *s_config;
    if (h.kind == Kind::ClearNVRAM)
      return ClearNVRAM();
    if (h.kind == Kind::ApplyNvram)
      return ApplyToSavedNvram();
    if (h.kind == Kind::GunTips)
    {
      SaveSetting("GunTipsShown", "\"\"");
      return "Gun calibration tips: shown again at each game's next start";
    }
    s_settingsChanged = true;
    auto all = s_allGames.find(index);
    if (all != s_allGames.end() && PerGame(h))
    {
      // the running game has its own: only the setting for all games changes
      all->second = value;
      SaveSetting(h.key, SettingText(h, value));
      if (!strcmp(h.key, "Supersampling"))
        SaveSetting("SupersamplingChosen", "1");
      return nullptr;
    }
    switch (h.kind)
    {
    case Kind::Bool:
      cfg.Get(h.key).SetValue(value != 0);
      SaveSetting(h.key, value ? "1" : "0");
      if (!strcmp(h.key, "HideNotWorking"))
        s_gamesChanged = true;
      return nullptr;
    case Kind::Choice:
      cfg.Get(h.key).SetValue(h.Value(value));
      SaveSetting(h.key, std::to_string(h.Value(value)));
      if (!strcmp(h.key, "Supersampling"))
        SaveSetting("SupersamplingChosen", "1");   // no longer set from the TV's resolution
      return nullptr;
    case Kind::HelpTime:
      cfg.Get(h.key).SetValue(HELP_SECONDS[value]);
      SaveSetting(h.key, std::to_string(HELP_SECONDS[value]));
      return nullptr;
    case Kind::FrameRate:
      cfg.Get(h.key).SetValue(value ? 60.0f : 57.524f);
      SaveSetting(h.key, value ? "60" : "57.524");
      return nullptr;
    case Kind::VideoOut:
      SaveSetting(h.key, value ? "120" : "60");
      return "Video output: used after restarting Supermodel";
    case Kind::Volume:
      cfg.Get(h.key).SetValue(value * 10);
      SaveSetting(h.key, std::to_string(value * 10));
      return nullptr;
    case Kind::Crosshairs:
      cfg.Get(h.key).SetValue(value);
      SaveSetting(h.key, std::to_string(value));
      return nullptr;
    case Kind::Aim:
      PS5Gyro::SetMotion(value == 0);
      SaveSetting(h.key, value == 0 ? "motion" : "stick");
      return nullptr;
    case Kind::Source:
      SaveSetting(h.key, SOURCE_KEYS[value]);
      return "Games from: used the next time the shelf opens";
    case Kind::StartIn:
      SaveSetting(h.key, value ? "list" : "shelf");
      return nullptr;
    case Kind::ClearNVRAM:
    case Kind::ApplyNvram:
    case Kind::GunTips:
      return nullptr;
    }
    return nullptr;
  }

  const char *embed_games_dir(void)
  {
    return s_romDir.c_str();
  }

  // Per-game settings (the shelf's "This game"): which settings a game can
  // have its own of, a game's own (or the one for all games when it has
  // none), changing it, and taking all of them away
  bool embed_setting_per_game(int index)
  {
    return index >= 0 && index < N(SETTINGS) && PerGame(SETTINGS[index]);
  }

  int embed_setting_get_game(int index, const char *path)
  {
    if (!embed_setting_per_game(index) || !path || !path[0])
      return embed_setting_get(index);
    const HostSetting &h = SETTINGS[index];
    for (auto &kv : PS5Ini::GetSection(GameSettingsPath(), FamilyOfPath(path)))
      if (kv.first == h.key)
        return SettingValue(h, kv.second);
    return embed_setting_get(index);
  }

  const char *embed_setting_set_game(int index, const char *path, int value)
  {
    if (!embed_setting_per_game(index) || !path || !path[0])
      return embed_setting_set(index, value);
    if (value < 0 || value >= SETTINGS[index].count || !s_config)
      return nullptr;
    const HostSetting &h = SETTINGS[index];
    const std::string family = FamilyOfPath(path);
    if (!PS5Ini::SetSection(GameSettingsPath(), family, { { h.key, SettingText(h, value) } }))
      printf("[station] could not save %s for %s to GameSettings.ini\n", h.key, family.c_str());
    s_settingsChanged = true;
    if (family == s_runFamily)
    {
      // the game playing: its own in force from now on
      if (!s_allGames.count(index))
        s_allGames[index] = LiveValue(*s_config, h, s_iniPath);
      SetLive(*s_config, h, value);
    }
    return nullptr;
  }

  void embed_settings_clear_game(const char *path)
  {
    if (!path || !path[0])
      return;
    const std::string family = FamilyOfPath(path);
    PS5Ini::RemoveSection(GameSettingsPath(), family);
    if (family == s_runFamily && s_config)
    {
      // the game playing: the settings for all games again
      for (auto &kv : s_allGames)
        SetLive(*s_config, SETTINGS[kv.first], kv.second);
      s_allGames.clear();
    }
    printf("[station] %s: its own settings taken away\n", family.c_str());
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
    if (it == s_titles.end() || HiddenAsNotWorking(key))
      return false;
    const ShelfGame &g = it->second;
    snprintf(out->title, sizeof(out->title), "%s", g.title.c_str());
    snprintf(out->set, sizeof(out->set), "%s", g.set.c_str());
    snprintf(out->version, sizeof(out->version), "%s", g.version.c_str());
    snprintf(out->maker, sizeof(out->maker), "%s", g.maker.c_str());
    snprintf(out->board, sizeof(out->board), "%s", g.board.c_str());
    snprintf(out->about, sizeof(out->about), "%s", g.about.c_str());
    snprintf(out->controls, sizeof(out->controls), "%s", g.controls);
    out->buttons = g.buttons;
    out->players = g.players;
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
  void ApplyGameSettings(const Game &game, Util::Config::Node *config, const std::string &iniPath)
  {
    // the last game's own taken away first (Aim with is kept outside the configuration)
    for (auto &kv : s_allGames)
      SetLive(*config, SETTINGS[kv.first], kv.second);
    s_allGames.clear();
    s_runFamily = FamilyOf(game.name, game.parent);
    for (auto &kv : PS5Ini::GetSection(GameSettingsPath(), s_runFamily))
      for (int i = 0; i < N(SETTINGS); i++)
        if (kv.first == SETTINGS[i].key && PerGame(SETTINGS[i]))
        {
          const HostSetting &h = SETTINGS[i];
          s_allGames[i] = LiveValue(*config, h, iniPath);
          SetLive(*config, h, SettingValue(h, kv.second));
          printf("[station] %s: its own %s = %s\n", s_runFamily.c_str(), h.key, kv.second.c_str());
        }
  }

  bool Run(const PS5Menu::Sources &src, const GameLoader &loader, Util::Config::Node *config,
           std::string *rom, std::string *error)
  {
    const std::map<std::string, Game> &games = loader.GetGames();
    s_config = config;
    s_iniPath = src.iniPath;
    const std::string &romDir = src.romDir;
    {
      std::lock_guard<std::mutex> lock(s_titlesLock);
      s_romDir = romDir;
      // Supermodel.ini's NFS share, the shelf's own NFS shares setting's
      // first one until it has its own (Settings > System > NFS shares)
      PS5Menu::Sources nfsSrc = src;
      if (nfsSrc.source.empty())
        nfsSrc.source = "both";
      s_nfsShare = PS5Menu::NfsRomFolderURL(nfsSrc);
      s_titles.clear();
      GroupGames(games);
      s_gamesCopy = games;
      s_games = &s_gamesCopy;
    }
    EmptyNfsCopyDir();   // the last game's copies from a share
    printf("[station] opening the shelf: %s%s%s, %zu known games\n", romDir.c_str(), s_nfsShare.empty() ? "" : " and ",
           s_nfsShare.c_str(), games.size());
    char path[1024] = {};
    const int picked = station_embedded_run(path, sizeof(path));
    if (picked)
      s_shelfPath = path;
    printf("[station] %s%s\n", picked ? "picked " : "left the shelf", picked ? path : "");
    if (!picked)
      return false;
    *rom = path;
    if (rom->compare(0, 5, "/nfs/") == 0)
    {
      // on one of the shelf's NFS shares: copied for this game only into a
      // folder of its own (removed as the shelf next opens: nothing of the
      // share's is kept on the console), through the shelf's own NFS client,
      // with the parent set beside it (clones). Its progress screen in the
      // shelf's look (its theme's font and colours), as the messages over the
      // game are, not the menu's own
      {
        const Look look = GetLook();
        PS5Menu::SetLook(look.fontRegular, look.pill, look.text, look.focus);
      }
      const std::string tempDir = NfsCopyDir();
      mkdir(tempDir.c_str(), 0777);
      const std::string dir = rom->substr(0, rom->find_last_of('/'));
      const std::string file = rom->substr(rom->find_last_of('/') + 1);
      std::vector<std::string> files = { file };
      std::string base = file.size() > 4 ? file.substr(0, file.size() - 4) : file;
      for (char &c : base)
        c = (char)tolower((unsigned char)c);
      auto it = games.find(base);
      if (it != games.end() && !it->second.parent.empty())
        files.push_back(it->second.parent + ".zip");
      else if (it != games.end())
      {
        // a parent set in Games.xml: its clones too, those on the share, but
        // only when its own zip lacks something (checked once it's here): a
        // family's parent may differ from MAME's, and the ROMs this set shares
        // be in one of them
        for (const auto &g : games)
          if (g.second.parent == base)
            files.push_back(g.first + ".zip");
      }
      const bool clonesFollow = it != games.end() && it->second.parent.empty();
      for (size_t i = 0; i < files.size(); i++)
      {
        if (i == 1 && clonesFollow)
        {
          const std::vector<std::string> whole = loader.CompleteGamesInZip(tempDir + "/" + file);
          if (std::find(whole.begin(), whole.end(), base) != whole.end())
          {
            printf("[station] %s has all its files: its other versions aren't copied\n", file.c_str());
            break;
          }
        }
        // copied on a thread of its own: the screen shows how far it is, and a
        // share that stops answering can be given up on with Circle
        struct Copy
        {
          std::atomic<uint64_t> done{ 0 }, total{ 0 };
          std::atomic<bool> stop{ false }, finished{ false };
          bool ok = false;
          char why[512] = {};
        };
        if (s_copyBusy)
        {
          *error = "The last copy from the NFS share is still waiting for the server. Try again in a moment.";
          rom->clear();
          return true;
        }
        auto copy = std::make_shared<Copy>();
        const std::string from = dir + "/" + files[i], to = tempDir + "/" + files[i];
        printf("[station] copying %s to %s\n", from.c_str(), to.c_str());
        s_copyBusy = true;
        std::thread([copy, from, to]() {
          copy->ok = station_embedded_copy(from.c_str(), to.c_str(),
            [](uint64_t done, uint64_t total, void *user) -> bool {
              Copy *c = (Copy *)user;
              c->done = done;
              c->total = total;
              return !c->stop;
            }, copy.get(), copy->why, sizeof(copy->why));
          copy->finished = true;
          s_copyBusy = false;
        }).detach();
        uint64_t lastDone = 0;
        uint32_t lastMove = SDL_GetTicks();
        bool cancelled = false;
        while (!copy->finished)
        {
          const uint64_t done = copy->done, total = copy->total;
          const uint32_t now = SDL_GetTicks();
          if (done != lastDone)
          {
            lastDone = done;
            lastMove = now;
          }
          const uint32_t still = (now - lastMove) / 1000;
          char line[320];
          if (total)
            snprintf(line, sizeof(line), "%s: %.1f of %.1f MB", files[i].c_str(), double(done) / 1048576.0,
                     double(total) / 1048576.0);
          else
            snprintf(line, sizeof(line), "%s: starting", files[i].c_str());
          char wait[96] = "";
          if (still >= 5)
            snprintf(wait, sizeof(wait), "No data from the share for %u s.", still);
          const float fraction = total ? float(double(done) / double(total)) : -1.0f;
          bool keepGoing;
          if (PS5Station::ShowLoading("Copying from the NFS share", fraction, line, wait, "{Circle} Stop", true))
          {
            // the shelf's loading screen, as the arcade Stations' NFS copies show it: Circle stops
            SDL_PumpEvents();
            keepGoing = !PS5Menu::PadButton(SDL_CONTROLLER_BUTTON_B);
          }
          else
          {
            std::string text = line;
            if (still >= 5)
              text += std::string("\n") + wait + " Hold Circle to give up.";
            keepGoing = PS5Menu::ShowProgress("Copying from the NFS share", text, fraction);
          }
          if (!keepGoing)
          {
            cancelled = true;
            copy->stop = true;
            break;
          }
          SDL_Delay(30);
        }
        if (cancelled)
        {
          printf("[station] copying %s given up after %.1f MB\n", files[i].c_str(), double(copy->done) / 1048576.0);
          *error = "Copying " + files[i] + " from the NFS share was stopped.";
          rom->clear();
          return true;
        }
        const bool ok = copy->ok;
        char why[512];
        snprintf(why, sizeof(why), "%s", copy->why);
        if (!ok && i > 0 && strncmp(why, "not found", 9) == 0)
        {
          // no parent set on the share: the console's own, if it has it (copied beside the game, where Supermodel
          // looks), else the game may not need it
          CopyLocalFile(romDir + "/" + files[i], to);
          continue;
        }
        if (!ok)
        {
          *error = "Could not copy " + files[i] + " from the NFS share: " + why;
          rom->clear();
          return true;
        }
      }
      *rom = tempDir + "/" + file;
      printf("[station] %s copied from the share to %s (for this game only)\n", file.c_str(), rom->c_str());
      // while Supermodel reads the ROMs: the loading screen the launch left, not the copy's last frame; no spinner, as
      // the ROMs are read on this thread and it would stand still
      ShowLoading("Loading", -1.0f, "Starting the game", "", "", false);
    }
    return true;
  }
}

namespace PS5Station
{
  bool ShowLoading(const std::string &heading, float progress, const std::string &line, const std::string &warning,
                   const std::string &hint, bool moving)
  {
    if (!station_embedded_loading)
      return false;
    station_embedded_loading(heading.c_str(), progress, line.c_str(), warning.c_str(), hint.c_str(), moving);
    return true;
  }
}

namespace PS5Station
{
  MenuResult Menu(const MenuHost &host)
  {
    MenuResult out;
    EmbedMenu m = {};
    m.game_path = s_shelfPath.c_str();
    m.frame = host.frame.empty() ? nullptr : host.frame.data();
    m.width = host.width;
    m.height = host.height;
    m.save_states = host.saveStates;
    m.save_state = host.saveState;
    m.load_state = host.loadState;
    m.reset = host.reset;
    m.user = host.user;
    m.in_test = host.inTest;
    m.button_count = host.buttonCount;
    m.button_name = host.buttonName;
    m.button_get = host.buttonGet;
    m.button_set = host.buttonSet;
    m.buttons_reset = host.buttonsReset;
    m.game_x = host.gameX;
    m.game_y = host.gameY;
    m.game_w = host.gameW;
    m.game_h = host.gameH;
    m.screens = host.screens;
    m.screens_set = host.screensSet;
    m.button_choices = host.buttonChoices;
    m.test_menu = host.testMenu;
    m.test_menu_set = host.testMenuSet;
    s_settingsChanged = false;
    const int r = station_embedded_menu(&m);
    out.action = r == EMBED_MENU_QUIT ? MenuAction::Quit
               : r == EMBED_MENU_COIN ? MenuAction::Coin
               : r == EMBED_MENU_TEST ? MenuAction::Test
               : MenuAction::Resume;
    out.settingsChanged = s_settingsChanged;
    printf("[station] in-game menu: %d%s\n", r, out.settingsChanged ? ", settings changed" : "");
    return out;
  }

  Look GetLook()
  {
    EmbedLook l;
    station_embedded_look(&l);
    Look out;
    out.fontRegular = l.font_regular;
    out.fontBold = l.font_bold;
    out.pill = l.pill;
    out.text = l.text;
    out.focus = l.focus;
    return out;
  }
}
