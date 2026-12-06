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

namespace PS5Station
{
  // Shows the shelf of the zips in romDir, named after games (Games.xml),
  // until one is picked: true with its path in *rom. False when the player
  // left the shelf (back to the main menu). The screen must be open. The
  // shelf comes back as it was left at the next call.
  bool Run(const std::string &romDir, const std::map<std::string, Game> &games, std::string *rom);
}
