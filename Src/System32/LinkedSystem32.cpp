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
 * LinkedSystem32.cpp
 *
 * Implementation of CLinkedSystem32. See LinkedSystem32.h.
 */

#include "System32/LinkedSystem32.h"
#include "Graphics/SuperAA.h"
#include "OSD/Video.h"
#include <algorithm>
#include <cstring>

static constexpr size_t EEPROM_SIZE = 0x80;

// Where each game keeps its settings in the EEPROM: a record with a checksum,
// twice. Found by changing them in the games' test menus.
struct CLinkedSystem32::LinkRecord
{
  struct Field
  {
    size_t at;
    uint8_t values[MAX_PLAYERS];   // for each machine
  };
  const char *game;
  unsigned seats;                  // players on each machine
  unsigned maxPlayers;
  const char *magic;               // what the record starts with
  uint32_t start;                  // the checksum (at 08, low byte first): LinkRecordCRC of dataSize bytes from 0A
  size_t dataSize;
  size_t copyFrom, copyDistance;   // the second record
  std::vector<Field> fields;
};

const CLinkedSystem32::LinkRecord *CLinkedSystem32::FindLinkRecord(const Game &game)
{
  static const std::vector<LinkRecord> records =
  {
    // The program's checksum, which the game puts in at its second start, with
    // the factory settings; 1 master, 2 slave; network ID
    { "f1lap", 1, 4, "S32A", 0xdebdeb00, 52, 0x08, 0x3c, 
      { { 0x04, { 0x5e, 0x5e, 0x5e, 0x5e } }, { 0x05, { 0xda, 0xda, 0xda, 0xda } }, { 0x24, { 1, 2, 2, 2 } }, { 0x25, { 1, 2, 3, 4 } } } },
    // Network ID, 1 the master
    { "radr", 1, 4, "SEGA", 0, 55, 0x00, 0x40, { { 0x1d, { 1, 2, 3, 4 } } } },
    // Network off; master; cabinet ID - 1
    { "orunners", 2, 4, "S32A", 0xdebdeb00, 59, 0x08, 0x3c, { { 0x20, { 0, 0 } }, { 0x21, { 1, 0 } }, { 0x22, { 0, 1 } } } },
    // One machine only: the program still has its link's routines, but starts
    // without calling them, whatever its EEPROM says
    { "scross", 2, 2, "SEGA", 0, 0, 0, 0, {} },
  };
  for (const LinkRecord &r : records)
    if (game.name == r.game || (game.parent == r.game && game.parent != "f1lap"))   // (F1 Super Lap's others have other checksums)
      return &r;
  return nullptr;
}

unsigned CLinkedSystem32::MaxPlayers(const Game &game)
{
  const LinkRecord *record = game.platform == Game::PLATFORM_SYSTEM32 ? FindLinkRecord(game) : nullptr;
  return record ? record->maxPlayers : 0;
}

std::vector<uint8_t> CLinkedSystem32::GetNVRAM(const CSystem32 &machine) const
{
  uint16_t words[EEPROM_SIZE / 2];
  machine.m_eeprom.GetContents(words, EEPROM_SIZE / 2);
  std::vector<uint8_t> bytes(EEPROM_SIZE);
  for (size_t i = 0; i < EEPROM_SIZE; i++)
    bytes[i] = uint8_t(words[i / 2] >> (i % 2 * 8));
  return bytes;
}

void CLinkedSystem32::SetNVRAM(CSystem32 &machine, const std::vector<uint8_t> &bytes) const
{
  uint16_t words[EEPROM_SIZE / 2];
  for (size_t i = 0; i < EEPROM_SIZE / 2; i++)
    words[i] = uint16_t(bytes[i * 2] | (bytes[i * 2 + 1] << 8));
  machine.m_eeprom.SetContents(words, EEPROM_SIZE / 2);
}

bool CLinkedSystem32::LinkSettings(std::vector<uint8_t> &bytes, size_t i) const
{
  const LinkRecord &r = *m_record;
  if (m_machines.size() == 1)
    return true;   // (two players on one machine: its own settings)
  auto sum = [&] { return LinkRecordCRC(r.start, &bytes[0x0a], r.dataSize); };
  if (memcmp(bytes.data(), r.magic, strlen(r.magic)) || sum() != (bytes[8] | (bytes[9] << 8)))
    return false;
  for (const LinkRecord::Field &f : r.fields)
    bytes[f.at] = f.values[i];
  const uint16_t crc = sum();
  bytes[8] = uint8_t(crc);
  bytes[9] = uint8_t(crc >> 8);
  memcpy(&bytes[r.copyFrom + r.copyDistance], &bytes[r.copyFrom], r.copyDistance);
  return true;
}

void CLinkedSystem32::ClearRAM(CSystem32 &machine) const
{
  std::fill(machine.m_workRAM.begin(), machine.m_workRAM.end(), uint8_t(0));
}

void CLinkedSystem32::RunSoundFrame(float gain)
{
  std::vector<CSystem32 *> others;
  for (size_t i = 1; i < m_machines.size(); i++)
    others.push_back(m_machines[i].get());
  m_machines[0]->MixAudio(others, gain);
}

// Every machine's screens in one image, with a black line between them
void CLinkedSystem32::RenderFrame(void)
{
  static constexpr size_t H = CSystem32Video::HEIGHT, GAP = 2;
  const size_t seats = m_record->seats, count = m_machines.size() * seats, rows = count > 2 ? 2 : 1;
  size_t w = 320;
  for (auto &m : m_machines)
    w = std::max(w, size_t(m->m_video.softwareWidth) / seats);
  const size_t width = w * 2 + GAP, height = H * rows + GAP * (rows - 1);
  std::vector<uint32_t> &image = m_picture.softwareImage;
  image.assign(width * height, 0xff000000);
  for (size_t n = 0; n < count; n++)
  {
    const CSystem32Render::VideoFrame &from = m_machines[n / seats]->m_video;
    const size_t fromWidth = from.softwareWidth, fw = fromWidth / seats, x = n % seats * fw;
    if (!from.valid || from.softwareImage.size() < fromWidth * H)
      continue;
    for (size_t y = 0; y < H; y++)
    {
      const uint32_t *src = &from.softwareImage[y * fromWidth + x];
      uint32_t *dst = &image[(n / 2 * (H + GAP) + y) * width + n % 2 * (w + GAP)];
      if (fw == w)
        std::copy_n(src, w, dst);
      else   // (320 beside 416 wide: the same shape)
        for (size_t i = 0; i < w; i++)
          dst[i] = src[i * fw / w];
    }
  }
  m_picture.valid = true;
  m_picture.softwareWidth = unsigned(width);
  m_picture.softwareHeight = unsigned(height);
  m_picture.aspect = m_machines[0]->m_config["Stretch"].ValueAsDefault<bool>(false) ? 0.0f : rows == 1 ? 8.0f / 3.0f : 4.0f / 3.0f;

  if (BeginFrameVideo() && m_render)
  {
    m_render->DrawFrame(m_picture);
    if (m_superAA)
      m_superAA->Draw();
  }
  EndFrameVideo();
}

void CLinkedSystem32::AttachRenderers(IRender2D *Render2DPtr, IRender3D *, SuperAA *superAA)
{
  m_render = dynamic_cast<CSystem32Render *>(Render2DPtr);
  m_superAA = superAA;
  if (!m_render)
    ErrorLog("System 32: the 2D renderer is not the System 32 renderer. Nothing will be drawn.");
}

Result CLinkedSystem32::Init(const Game &game, const ROMSet &rom_set)
{
  for (auto &m : m_machines)
  {
    if (Result::OKAY != m->Init(game, rom_set))
      return Result::FAIL;
    m->m_softwareRender = true;
  }
  if (m_machines.size() > 1)
    for (size_t i = 0; i < m_machines.size(); i++)
      m_machines[i]->SetLinkedVoices(&m_voices, unsigned(i));
  return Start(MAX_PLAYERS);
}

CLinkedSystem32::CLinkedSystem32(const Game &game, Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players)
  : CLinkedMachines("System 32", config, inputs, outputs, std::clamp(players, 2u, FindLinkRecord(game)->maxPlayers), FindLinkRecord(game)->seats),
    m_record(FindLinkRecord(game))
{
  if (m_record->seats == 2)
    for (size_t i = 0; i < m_machines.size(); i++)
      m_machines[i]->m_inputs2 = PlayerInputs(unsigned(i) * 2 + 1);
}
