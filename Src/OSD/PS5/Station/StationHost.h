/*
 * Supermodel PS5 port (Vulkan): StubStation's shelf inside Supermodel.
 *
 * JJBurtenshaw's StubStation-PS5 (GPL-3.0-or-later), built with
 * tools/build-embedded.sh into one object (station.o) that this build links:
 * its interface draws on Supermodel's Vulkan screen and hands the game picked
 * on its shelf back to Supermodel. "Launch SS" in the main menu opens it.
 */
#pragma once

#include <map>
#include <string>
#include <vector>
#include <cstdint>

#include "Game.h"
#include "GameLoader.h"
#include "Util/NewConfig.h"
#include "OSD/PS5/PS5Menu.h"

namespace PS5Station
{
  // Shows the shelf of the zips in src.romDir and in the NFS share's ROM
  // folder, named after the loader's games (Games.xml), until one is picked: true with
  // its path in *rom (a game on the share: copied to src.romDir first).
  // False when the player left the shelf (back to the main menu), or with
  // *error when the game couldn't be copied. The screen must be open. The
  // shelf comes back as it was left at the next call.
  // Its Settings show Supermodel's own too (but the 3D test and debug rows),
  // changed in *config and saved to src.iniPath as the main menu does.
  // As a game starts, once its configuration is built: the game's own
  // settings (the shelf's "This game", kept in Config/GameSettings.ini under
  // its parent set's name) laid over those for all games in *config
  void ApplyGameSettings(const Game &game, Util::Config::Node *config, const std::string &iniPath);

  bool Run(const PS5Menu::Sources &src, const GameLoader &loader, Util::Config::Node *config,
           std::string *rom, std::string *error);

  // The in-game menu (L3+R3 held): the Station's, over the paused game's
  // picture (frame: R, G, B, A bytes), until the player goes back to the game
  // or leaves it. Save state, Load state and Reset call the host's functions
  // while it shows.
  struct MenuHost
  {
    std::vector<uint8_t> frame;
    int width = 0, height = 0;
    bool saveStates = false;
    bool inTest = false;   // in the board's test menu: offered as Leave test menu
    bool (*saveState)(const char *path, void *user) = nullptr;
    bool (*loadState)(const char *path, void *user) = nullptr;
    void (*reset)(void *user) = nullptr;
    // the game's buttons (Buttons): each one's name, and which of the pad's
    // (Cross, Circle, Square, Triangle, L1, R1, L2, R2, None; -1 another)
    int (*buttonCount)(void *user) = nullptr;
    const char *(*buttonName)(int index, void *user) = nullptr;
    int (*buttonGet)(int index, void *user) = nullptr;
    void (*buttonSet)(int index, int choice, void *user) = nullptr;
    void (*buttonsReset)(void *user) = nullptr;
    // a row's choices: 0 the pad's buttons as above, 2 Off and On (Invert
    // left/right, Invert up/down)
    int (*buttonChoices)(int index, void *user) = nullptr;
    void *user = nullptr;
    // where the game's picture is in frame (its letterbox around it): the
    // in-game menu's Screenshot keeps only the picture
    int gameX = 0, gameY = 0, gameW = 0, gameH = 0;
    // a System Multi 32 game's screens: 0 not one, 1 the left one alone, 2
    // both; screensSet changes it (both true: the two)
    int screens = 0;
    void (*screensSet)(bool both, void *user) = nullptr;
    // Enable Test Menu, kept for the game (off at first): on, D-pad up presses
    // the board's Test button and D-pad down its Service button, once a press;
    // testMenuSet changes it (none: the menu doesn't offer it)
    bool testMenu = false;
    void (*testMenuSet)(bool on, void *user) = nullptr;
  };
  enum class MenuAction { Resume, Quit, Coin, Test };
  struct MenuResult
  {
    MenuAction action = MenuAction::Resume;
    bool settingsChanged = false;   // a setting was changed: the renderers are made again
  };
  MenuResult Menu(const MenuHost &host);

  // The shelf's look (its theme's fonts and colours, 0xAARRGGBB), for the
  // host's messages over a game in the Station's style; empty fonts before
  // the shelf has run
  struct Look
  {
    std::string fontRegular, fontBold;
    uint32_t pill = 0xf0202430, text = 0xffffffff, focus = 0xff4da3ff;
  };
  Look GetLook();

  // One frame of the arcade Stations' loading screen (LindberghStation's, as
  // the shelf shows it while a game starts) over the picked game's title
  // screen: heading over the game's name, a bar (progress 0 to 1, < 0 not
  // known), a line with a turning spinner, a warning and a hint ("" for
  // none). moving: drawn again each frame (with the spinner); false for a
  // last frame before this thread stays busy (no spinner, nothing moving).
  // False when the shelf has none (an older StubStation): nothing drawn.
  bool ShowLoading(const std::string &heading, float progress, const std::string &line, const std::string &warning,
                   const std::string &hint, bool moving);
}
