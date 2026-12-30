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
 * LinkedModel1.h
 *
 * Header file for CLinkedModel1: two to four Model 1 machines linked as
 * cabinets are, on a split screen (LinkedMachines.h). For Virtua Racing and
 * Wing War (a link of two: 3 or 4 players are two duels).
 */

#ifndef INCLUDED_LINKEDMODEL1_H
#define INCLUDED_LINKEDMODEL1_H

#include "Model3/LinkedMachines.h"
#include "Model1/Model1.h"

class CSplitRender;

class CLinkedModel1: public CLinkedMachines<CModel1>
{
public:
  // The most players of a game whose link settings are known, 0 for others
  static unsigned MaxPlayers(const Game &game);

  void RenderFrame(void) override;
  void AttachRenderers(IRender2D *Render2DPtr, IRender3D *Render3DPtr, SuperAA *superAA) override;
  Result Init(const Game &game, const ROMSet &rom_set) override;

  // players: number of machines, 2 to MAX_PLAYERS
  CLinkedModel1(Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players);
  ~CLinkedModel1(void) { Stop(); }

private:
  std::vector<uint8_t> GetNVRAM(const CModel1 &machine) const override;
  void SetNVRAM(CModel1 &machine, const std::vector<uint8_t> &bytes) const override;
  std::vector<uint8_t> MergeNVRAM(const std::vector<uint8_t> &own, const std::vector<uint8_t> &settings) const override;
  bool LinkSettings(std::vector<uint8_t> &bytes, size_t i) const override;
  void ClearRAM(CModel1 &machine) const override;
  void RunSoundFrame(float gain) override;

  bool m_wingWar = false;                 // else Virtua Racing
  CSplitRender *m_render = nullptr;
  SuperAA      *m_superAA = nullptr;
};

#endif  // INCLUDED_LINKEDMODEL1_H
