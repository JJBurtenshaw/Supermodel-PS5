/*
 * Supermodel PS5 port: how to calibrate the gun games that have a gun
 * calibration in their test menus, shown once as each first starts
 * (PS5Menu::ShowTip, from Main.cpp; Settings > Controls > "Show gun
 * calibration tips again" shows them again). The steps were followed in each
 * game's test menu; on the pad the test menu is D-pad up held 1 s (Test),
 * D-pad down (Service), R2 the trigger and Options Start.
 */
#pragma once

#include <string>
#include <vector>

namespace PS5GunTips
{
  struct Tip
  {
    const char *game;            // a set, or its parent
    const char *title;
    std::vector<const char *> lines;
  };

  inline const std::vector<Tip> &Tips()
  {
    static const std::vector<Tip> tips = {
      { "bel", "Behind Enemy Lines: gun calibration",
        { "Supermodel sets a calibration when there is none. If your aim is off, calibrate:",
          "1. Hold D-pad up for 1 second: the test menu.",
          "2. D-pad down to GUN CALIBRATION, then hold D-pad up to choose it.",
          "3. Aim at the lower left as far as it goes and pull R2,",
          "    then at the upper right as far as it goes and pull R2.",
          "4. The same for player 2 (the second controller), or the same again with yours.",
          "5. YES (SAVE) is chosen: hold D-pad up. Then EXIT with D-pad down and D-pad up held." } },
      { "lamachin", "L.A. Machineguns: aim set",
        { "Supermodel sets the gun's range when there is none. If your aim is off, set it:",
          "1. Hold D-pad up for 1 second: the test menu.",
          "2. D-pad down to AIM SET, then hold D-pad up to choose it.",
          "3. Pull R2, then aim at all four edges of the screen as far as they go,",
          "    until player 1's X and Y read Max 255 and Min 0.",
          "4. Hold D-pad up to leave, then EXIT the test menu the same way." } },
      { "lostwsga", "The Lost World: gun adjustment",
        { "If your aim is off, adjust the gun:",
          "1. Hold D-pad up for 1 second: the test menu.",
          "2. D-pad down to GUN SETTING, hold D-pad up, then GUN ADJUSTMENT the same way.",
          "3. For RIGHT, LEFT, TOP, BOTTOM and CENTER in turn: aim at that white mark",
          "    (the middle of the cross for CENTER) and pull R2. Options moves to the next.",
          "4. Hold D-pad up to leave, then EXIT the test menu the same way." } },
    };
    return tips;
  }

  // The tip for a game (by its set or its parent's), or null
  inline const Tip *Find(const std::string &game, const std::string &parent)
  {
    for (const Tip &t : Tips())
      if (game == t.game || parent == t.game)
        return &t;
    return nullptr;
  }

  // The games whose tip was shown, as kept in Supermodel.ini (GunTipsShown:
  // "bel,lamachin"): whether it lists this one
  inline bool Listed(const std::string &list, const std::string &game)
  {
    size_t from = 0;
    while (from <= list.size())
    {
      size_t comma = list.find(',', from);
      if (comma == std::string::npos)
        comma = list.size();
      if (list.compare(from, comma - from, game) == 0 && comma - from == game.size())
        return true;
      from = comma + 1;
    }
    return false;
  }
}
