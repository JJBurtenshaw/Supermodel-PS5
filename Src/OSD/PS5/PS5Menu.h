/*
 * Supermodel PS5 port: controller menus drawn with Dear ImGui.
 *
 *  - Main menu: shown at start, with Select game, Options and About.
 *  - ROM picker: a full-screen list of the ROM sets in ROMs/, shown at start
 *    and after "Change game".
 *  - In-game menu: opened with a touchpad press. It pauses the game and offers
 *    resume, insert coin, save/load state, reset, settings, change game and
 *    quit. Settings are written to Supermodel.ini at once.
 *
 * Main.cpp does what the menu asks for (see Action): the menu itself only
 * changes settings.
 */
#ifndef INCLUDED_PS5MENU_H
#define INCLUDED_PS5MENU_H

#include <map>
#include <string>
#include <vector>
#include <SDL.h>

#include "Game.h"
#include "Util/NewConfig.h"

struct SDL_Window;

namespace PS5Menu
{
  bool Init(SDL_Window *window);
  void Shutdown();

  // Full-screen ROM picker (blocking). Lists the .zip files in romDir and on
  // the NFS share, named after Games.xml where they match, with Skraper art
  // from media/ folders. Returns the chosen file's (local) path, or "" to
  // quit. error, when not empty, is shown above the list.
  struct Sources
  {
    std::string romDir;      // local ROM zips (NFS ROM sets are copied here when chosen)
    std::string configDir;   // ends with '/'
    std::string nfsURL;      // nfs://server/export/folder, or "" for none
    std::string nfsFolder;   // ROM folder under it, or "" to search for it
    std::string source;      // "local", "nfs", "both", or "" to ask
    std::string iniPath;     // the choices above are saved here
  };

  // The NFS share's ROM folder as a URL (nfs://server/export/folder), as the
  // game list found it, or "" when games don't come from a share.
  std::string NfsRomFolderURL(const Sources &src);
  // A full-screen progress line (fraction < 0: none). False when Circle is
  // held: the caller stops.
  bool ShowProgress(const std::string &title, const std::string &line, float fraction);

  // On-screen keyboard (blocking). True if Done, with *text changed.
  bool EditText(const std::string &title, const std::string &hint, std::string *text);
  // With back set, the picker offers "Main menu" (and Circle) instead of
  // "Quit Supermodel": choosing it returns "" with *back true.
  std::string PickROM(const Sources &src, const std::map<std::string, Game> &games,
                      const std::string &lastROM, const std::string &error, bool *back = nullptr);

  // The main menu (blocking), shown at start: the Supermodel logo, then
  // Select game, Options, About and Quit. Options change config (the run-time
  // settings) and save them, with the ROM source and NFS share, to
  // src.iniPath. Returns true for Select game, false to quit. With
  // launchStation, a "Launch SS" row too: true with *launchStation set.
  bool MainMenu(const Sources &src, const std::map<std::string, Game> &games, Util::Config::Node *config,
                bool *launchStation = nullptr);

  // A full-screen question (blocking). Returns the chosen option's index, or
  // -1 when the app is asked to quit.
  int Ask(const std::string &title, const std::string &text, const std::vector<std::string> &options);

  enum class Action
  {
    None,
    InsertCoin,     // menu closed: pulse coin 1
    TestButton,     // menu closed: press the Test button (opens the game's test menu)
    Screenshot,     // menu closed: save the next frames' picture (Screenshots/)
    SaveState,      // menu stays open
    LoadState,      // menu stays open: closed by the caller once loaded
    Reset,          // menu closed
    ChangeGame,     // leave the game for the ROM picker
    Quit,           // leave Supermodel
    VideoChanged,   // WideScreen/Stretch/WideBackground changed: rebuild renderers
  };

  struct Context
  {
    Util::Config::Node *config = nullptr;   // run-time config (changed live)
    std::string iniPath;                    // settings are saved here
    const Game *game = nullptr;
    unsigned *saveSlot = nullptr;
  };

  // True once L3 and R3 have been held together for half a second (any
  // controller), or once per F10 press on a keyboard.
  bool TogglePressed();
  // The touchpad: once a pad's touchpad is pressed and let go, that pad's
  // number (1-4, its JOYn), else 0.
  int TouchpadGesture();
  // A button held on any controller
  bool PadButton(SDL_GameControllerButton b);
  void Open();
  void Close();
  bool IsOpen();
  // No Cross/Circle held: the game can resume without seeing the press that
  // closed the menu.
  bool ButtonsReleased();

  // Draws the menu over the current frame; call before the buffer swap.
  void Draw(const Context &ctx);

  // Light gun crosshairs over the game (Vulkan build), drawn with ImGui while
  // the menu is closed. x, y: 0..1 within the game's picture; the picture is
  // at (vx, vy) and vw x vh, in 0..1 of the screen.
  struct Crosshair { bool show = false; float x = 0, y = 0; };
  // corner: text shown at the top left of the screen (the frame rate), or null.
  void DrawGameOverlay(const Crosshair c[2], float vx, float vy, float vw, float vh, const char *corner);
  // The action chosen in the last Draw(), once.
  Action TakeAction();
  // A line shown at the bottom of the menu (e.g. "State saved"); over the
  // game, a message (Notify).
  void SetStatus(const std::string &text);
  // A message over the game for a few seconds, as the Station shows its own
  // (a pill at the bottom), in the look SetLook gives: the shelf theme's
  // font (a .ttf path) and its colours (0xAARRGGBB)
  void Notify(const std::string &text);
  // A toast whose text changes in place (no new one sliding up), shown until
  // the seconds pass with no change: the wheel's force strength
  void NotifyLive(const std::string &text, float seconds);
  // The buttons' help as a game starts (Settings > Controls > Help when a game starts): its lines in a panel at the
  // bottom left for `seconds`, fading out; 0 shows none. testMenu: the
  // game's Enable Test Menu is on (D-pad up Test, D-pad down Service shown)
  void ShowGameHelp(float seconds, bool testMenu = false);
  // A tip over the game (the gun calibration of a gun game, GunTips.h): its
  // title and lines in a panel in the middle, until Cross is pressed or a
  // minute has gone by
  void ShowTip(const std::string &title, const std::vector<std::string> &lines);
  void SetLook(const std::string &font, uint32_t pill, uint32_t text, uint32_t focus);
}

#endif
