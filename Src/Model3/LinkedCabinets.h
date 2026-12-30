/**
 ** Supermodel
 ** A Sega Model Series Arcade Emulator.
 **
 ** This file is part of Supermodel.
 **
 ** Supermodel is free software: you can redistribute it and/or modify it under
 ** the terms of the GNU General Public License as published by the Free
 ** Software Foundation, either version 3 of the License, or (at your option)
 ** any later version.
 **
 ** Supermodel is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 ** more details.
 **
 ** You should have received a copy of the GNU General Public License along
 ** with Supermodel.  If not, see <http://www.gnu.org/licenses/>.
 **/

/*
 * LinkedCabinets.h
 *
 * Which games play on a split screen of linked cabinets.
 */

#ifndef INCLUDED_LINKEDCABINETS_H
#define INCLUDED_LINKEDCABINETS_H

#include "Model1/LinkedModel1.h"
#include "Model2/LinkedModel2.h"
#include "Model3/LinkedModel3.h"
#include "System32/LinkedSystem32.h"
#include <algorithm>

namespace LinkedCabinets
{
  // The most players, 0 for a game that doesn't
  inline unsigned MaxPlayers(const Game &game)
  {
    return std::max({ CLinkedModel1::MaxPlayers(game), CLinkedModel2::MaxPlayers(game), CLinkedModel3::MaxPlayers(game), CLinkedSystem32::MaxPlayers(game) });
  }
}

#endif  // INCLUDED_LINKEDCABINETS_H
