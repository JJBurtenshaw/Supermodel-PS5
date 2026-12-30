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
 * LinkedModel1.cpp
 *
 * Implementation of CLinkedModel1. See LinkedModel1.h.
 */

#include "Model1/LinkedModel1.h"
#include "Model1/Model1SoundBoard.h"
#include "Graphics/SplitRender.h"
#include "Graphics/SuperAA.h"
#include "OSD/Video.h"
#include <algorithm>
#include <cstring>

// The NVRAM as bytes: RAM A (64 KB), then the I/O board's EEPROM (80)
static constexpr size_t RAM_SIZE = 0x10000, EEPROM_SIZE = 0x80;

// The settings record is in RAM A and in the EEPROM (found by changing the
// settings in the games' test menus)
static constexpr size_t VR_RECORD = 0xdc80, VR_SIZE = 0x80;             // "SEGA", at 08 the checksum of 0A-7F (as Daytona USA's)
static constexpr size_t WINGWAR_RECORD = 0xf800, WINGWAR_SIZE = 0x80;   // "S32AF0", at 08 the checksum of 0A-44, twice

unsigned CLinkedModel1::MaxPlayers(const Game &game)
{
  return game.platform == Game::PLATFORM_MODEL1 && (game.name == "vr" || game.name == "vformula" || game.name == "wingwar") ? MAX_PLAYERS : 0;
}

std::vector<uint8_t> CLinkedModel1::GetNVRAM(const CModel1 &machine) const
{
  std::vector<uint8_t> bytes(RAM_SIZE + EEPROM_SIZE);
  memcpy(bytes.data(), machine.m_ramA.data(), RAM_SIZE);
  memcpy(&bytes[RAM_SIZE], &machine.m_dpram[0x100], EEPROM_SIZE);
  return bytes;
}

void CLinkedModel1::SetNVRAM(CModel1 &machine, const std::vector<uint8_t> &bytes) const
{
  memcpy(machine.m_ramA.data(), bytes.data(), RAM_SIZE);
  memcpy(&machine.m_dpram[0x100], &bytes[RAM_SIZE], EEPROM_SIZE);
}

// The settings from the first machine, the rest (high scores) its own, unless
// it has never run
std::vector<uint8_t> CLinkedModel1::MergeNVRAM(const std::vector<uint8_t> &own, const std::vector<uint8_t> &settings) const
{
  const size_t at = m_wingWar ? WINGWAR_RECORD : VR_RECORD, size = m_wingWar ? WINGWAR_SIZE : VR_SIZE;
  if (memcmp(&own[at], &settings[at], 4))
    return settings;
  std::vector<uint8_t> bytes = own;
  std::copy_n(&settings[at], size, &bytes[at]);
  std::copy_n(&settings[RAM_SIZE], EEPROM_SIZE, &bytes[RAM_SIZE]);
  return bytes;
}

bool CLinkedModel1::LinkSettings(std::vector<uint8_t> &bytes, size_t i) const
{
  for (uint8_t *record : { &bytes[m_wingWar ? WINGWAR_RECORD : VR_RECORD], &bytes[RAM_SIZE] })
  {
    if (!m_wingWar)
    {
      // (three more bytes push the last ones through)
      auto sum = [record] { uint8_t data[0x79] = {}; memcpy(data, record + 0x0a, 0x76); return LinkRecordCRC(0, data, sizeof(data)); };
      if (memcmp(record, "SEGA", 4) || sum() != (record[8] | (record[9] << 8)))
        return false;
      record[0x0c] = i == 0 ? 1 : 2;   // 0 no link, 1 master, 2 slave
      record[0x22] = uint8_t(i);       // car colour
      const uint16_t crc = sum();
      record[0x08] = uint8_t(crc);
      record[0x09] = uint8_t(crc >> 8);
      continue;
    }
    auto sum = [record] { return LinkRecordCRC(0x83ac0000, record + 0x0a, 59); };
    if (memcmp(record, "S32AF0", 6) || sum() != (record[8] | (record[9] << 8)))
      return false;
    const bool alone = m_machines.size() % 2 && i + 1 == m_machines.size();
    record[0x24] = alone ? 0 : 1;           // 1: linked
    record[0x25] = uint8_t(i % 2 + 1);      // 1 master, 2 slave
    const uint16_t crc = sum();
    record[0x08] = uint8_t(crc);
    record[0x09] = uint8_t(crc >> 8);
    memcpy(record + 0x44, record + 0x08, 0x3c);
  }
  return true;
}

void CLinkedModel1::ClearRAM(CModel1 &machine) const
{
  std::fill(machine.m_ramB.begin(), machine.m_ramB.end(), uint16_t(0));
}

void CLinkedModel1::RunSoundFrame(float gain)
{
  std::vector<CModel1SoundBoard *> others;
  for (size_t i = 1; i < m_machines.size(); i++)
    if (m_machines[i]->m_soundBoard)
      others.push_back(m_machines[i]->m_soundBoard.get());
  if (m_machines[0]->m_soundBoard)
    m_machines[0]->m_soundBoard->RunFrameWith(others, gain);
}

void CLinkedModel1::RenderFrame(void)
{
  if (BeginFrameVideo() && m_render)
  {
    std::vector<const CModel1Render::VideoFrame *> frames;
    for (auto &m : m_machines)
      frames.push_back(&m->m_video);
    m_render->DrawFrames(frames);
    if (m_superAA)
      m_superAA->Draw();
  }
  EndFrameVideo();
}

void CLinkedModel1::AttachRenderers(IRender2D *Render2DPtr, IRender3D *Render3DPtr, SuperAA *superAA)
{
  m_render = dynamic_cast<CSplitRender *>(Render2DPtr);
  m_superAA = superAA;
  if (!m_render || m_render->Players() != Players())
  {
    ErrorLog("Model 1: the 2D renderer is not a split screen's for %u machines. Nothing will be drawn.", Players());
    m_render = nullptr;
    return;
  }
  for (unsigned i = 0; i < Players(); i++)
    m_machines[i]->AttachRenderers(m_render->Cell(i), Render3DPtr, nullptr);
}

Result CLinkedModel1::Init(const Game &game, const ROMSet &rom_set)
{
  m_wingWar = game.name == "wingwar";
  for (auto &m : m_machines)
  {
    if (Result::OKAY != m->Init(game, rom_set))
      return Result::FAIL;
    m->m_softwareRender = false;   // (the split screen is drawn by the GPU)
  }
  for (size_t i = 0; i < m_machines.size(); i++)
    if (m_machines[i]->m_soundBoard)
      m_machines[i]->m_soundBoard->SetLinkedVoices(&m_voices, unsigned(i));
  return Start(m_wingWar ? 2 : MAX_PLAYERS);
}

CLinkedModel1::CLinkedModel1(Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players)
  : CLinkedMachines("Model 1", config, inputs, outputs, std::clamp(players, 2u, MAX_PLAYERS), 1)
{
}
