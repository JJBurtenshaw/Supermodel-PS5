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
 * LinkedSystem32.h
 *
 * Header file for CLinkedSystem32: System 32 machines linked as cabinets are,
 * on a split screen (LinkedMachines.h). For F1 Super Lap and Rad Rally, a
 * machine for each player, and the Multi 32's OutRunners and Stadium Cross,
 * whose machines have two screens and two players: 2 play on one machine, 3 or
 * 4 on two linked ones (OutRunners; Stadium Cross doesn't link).
 *
 * The machines' screens are mixed in software (System32SoftwareRender) and
 * put together in one image: two side by side, three or four in two rows.
 */

#ifndef INCLUDED_LINKEDSYSTEM32_H
#define INCLUDED_LINKEDSYSTEM32_H

#include "Model3/LinkedMachines.h"
#include "System32/System32.h"

class CLinkedSystem32: public CLinkedMachines<CSystem32>
{
public:
  // The most players of a game whose link settings are known, 0 for others
  static unsigned MaxPlayers(const Game &game);

  void RenderFrame(void) override;
  void AttachRenderers(IRender2D *Render2DPtr, IRender3D *Render3DPtr, SuperAA *superAA) override;
  Result Init(const Game &game, const ROMSet &rom_set) override;

  // players: 2 to MAX_PLAYERS
  CLinkedSystem32(const Game &game, Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players);
  ~CLinkedSystem32(void) { Stop(); }

private:
  struct LinkRecord;
  static const LinkRecord *FindLinkRecord(const Game &game);

  std::vector<uint8_t> GetNVRAM(const CSystem32 &machine) const override;
  void SetNVRAM(CSystem32 &machine, const std::vector<uint8_t> &bytes) const override;
  bool LinkSettings(std::vector<uint8_t> &bytes, size_t i) const override;
  void ClearRAM(CSystem32 &machine) const override;
  void RunSoundFrame(float gain) override;

  const LinkRecord *m_record;
  CSystem32Render  *m_render = nullptr;
  SuperAA          *m_superAA = nullptr;
  CSystem32Render::VideoFrame m_picture;   // all the screens
};

#endif  // INCLUDED_LINKEDSYSTEM32_H
