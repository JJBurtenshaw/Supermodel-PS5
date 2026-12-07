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

#include "Game.h"
#include "Util/NewConfig.h"
#include "OSD/PS5/PS5Menu.h"

namespace PS5Station
{
  // Shows the shelf of the zips in src.romDir and in the NFS share's ROM
  // folder, named after games (Games.xml), until one is picked: true with
  // its path in *rom (a game on the share: copied to src.romDir first).
  // False when the player left the shelf (back to the main menu), or with
  // *error when the game couldn't be copied. The screen must be open. The
  // shelf comes back as it was left at the next call.
  // Its Settings show Supermodel's own too (but the 3D test and debug rows),
  // changed in *config and saved to src.iniPath as the main menu does.
  bool Run(const PS5Menu::Sources &src, const std::map<std::string, Game> &games, Util::Config::Node *config,
           std::string *rom, std::string *error);
}
