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
 * LinkedModel2.cpp
 *
 * Implementation of CLinkedModel2. See LinkedModel2.h.
 */

#include "Model2/LinkedModel2.h"
#include "Model1/Model1SoundBoard.h"
#include "Model3/SoundBoard.h"
#include "Graphics/SplitRender.h"
#include "Graphics/SuperAA.h"
#include "Inputs/Inputs.h"
#include "OSD/Logger.h"
#include "OSD/Video.h"
#include "BlockFile.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <system_error>
#include <type_traits>

// Daytona USA's settings record: 128 bytes, kept twice at the start of backup
// RAM and once in the I/O board's EEPROM. The game takes a copy whose CRC is
// right, and puts back backup RAM from the EEPROM when they differ.
//   00  "SEGA"
//   08  CRC-16 (polynomial 1021, starting from 0) of 0A-7F, low byte first
//   0B  link: 0 single, 1 master, 2 slave
//   0C  car number - 1
//   1B  country: 1 Japan, 2 export (7C goes with it)
static constexpr size_t RECORD_SIZE = 0x80;

// The factory settings, for export
static const uint8_t s_defaultRecord[0x40] =
{
  0x53, 0x45, 0x47, 0x41, 0x40, 0x82, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00,
  0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x02, 0x02, 0x14, 0x1C, 0x00, 0x01, 0x00, 0x01, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static uint16_t RecordCRC(const uint8_t *record)
{
  uint16_t crc = 0;
  for (size_t i = 0x0a; i < RECORD_SIZE; i++)
  {
    crc ^= uint16_t(record[i] << 8);
    for (int bit = 0; bit < 8; bit++)
      crc = uint16_t(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
  }
  return crc;
}

static bool RecordValid(const uint8_t *record)
{
  return !memcmp(record, "SEGA", 4) && RecordCRC(record) == (record[8] | (record[9] << 8));
}

// The other games keep their settings in the EEPROM alone: a record with a
// checksum, in some twice. Found by changing them in the games' test menus.
struct CLinkedModel2::LinkRecord
{
  enum class Sum
  {
    CRC,      // CRC-16 (polynomial 1021, starting from FFFF, inverted)
    CRCAdd,   // the same with the polynomial added to 32 bits from "start"
    CRCXor,   // the same with it put in by exclusive or, as it should be
    Bytes     // of the bytes
  };
  struct Field
  {
    size_t at;
    uint8_t mask;
    uint8_t values[MAX_PLAYERS];   // for each machine
    uint8_t perPlayer;             // added for each machine in the link
  };
  const char *game;
  const char *magic;               // what the record starts with, or null
  Sum sum;
  uint32_t start;
  size_t sumAt, dataAt, dataSize;  // the checksum (low byte first) and what it covers
  size_t copyFrom, copyDistance;   // the second record, or 0
  bool pairs;                      // the link is for two: 3 or 4 machines make two of them
  std::vector<Field> fields;
};

const CLinkedModel2::LinkRecord *CLinkedModel2::FindLinkRecord(const Game &game)
{
  using Sum = LinkRecord::Sum;
  static const std::vector<LinkRecord> records =
  {
    // Link type: car 1 to 4. (The test menu puts 1.2 in the float at 10 with it, 1.0 without)
    { "srallyc", nullptr, Sum::CRC, 0, 0x00, 0x02, 0x22, 0, 0, false,
      { { 0x0b, 0xff, { 1, 2, 3, 4 }, 0 }, { 0x10, 0xff, { 0x9a, 0x9a, 0x9a, 0x9a }, 0 }, { 0x11, 0xff, { 0x99, 0x99, 0x99, 0x99 }, 0 },
        { 0x12, 0xff, { 0x99, 0x99, 0x99, 0x99 }, 0 }, { 0x13, 0xff, { 0x3f, 0x3f, 0x3f, 0x3f }, 0 } } },
    // Link type: 1 master, 2 slave; bike colour
    { "manxtt", nullptr, Sum::CRC, 0, 0x00, 0x02, 0x36, 0, 0, false,
      { { 0x0b, 0xff, { 1, 2, 2, 2 }, 0 }, { 0x0c, 0xff, { 0, 1, 2, 3 }, 0 } } },
    // Link type: car 1 to 6 in the upper bits
    { "stcc", "SEGASTCb", Sum::CRC, 0, 0x08, 0x10, 0x70, 0, 0, false,
      { { 0x10, 0xe0, { 0x20, 0x40, 0x60, 0x80 }, 0 } } },
    // Network type: 1 master, 2 slave; cabinet ID
    { "motoraid", "S32A", Sum::CRCAdd, 0xdebdec00, 0x08, 0x0a, 34, 0x08, 0x24, false,
      { { 0x1e, 0xff, { 1, 2, 2, 2 }, 0 }, { 0x1f, 0xff, { 0, 1, 2, 3 }, 0 } } },
    { "indy500", "S32A", Sum::CRCAdd, 0xdebdec00, 0x08, 0x0a, 34, 0x08, 0x24, false,
      { { 0x1e, 0xff, { 1, 2, 2, 2 }, 0 }, { 0x1f, 0xff, { 0, 1, 2, 3 }, 0 } } },
    // Link type: car number (the first is the master); link max: 1 for two cars
    { "overrev", "S32A", Sum::CRCAdd, 0xdebdeb00, 0x08, 0x0a, 50, 0x08, 0x34, false,
      { { 0x35, 0xff, { 0, 1, 2, 3 }, 0 }, { 0x36, 0xff, { 0xff, 0xff, 0xff, 0xff }, 1 } } },
    // Link max; no link; master; car number
    { "sgt24h", "S32A", Sum::Bytes, 0, 0x08, 0x0a, 30, 0x08, 0x20, false,
      { { 0x19, 0xff, { 0, 0, 0, 0 }, 1 }, { 0x1a, 0xff, { 0, 0, 0, 0 }, 0 }, { 0x1b, 0xff, { 1, 0, 0, 0 }, 0 }, { 0x1c, 0xff, { 0, 1, 2, 3 }, 0 } } },
    // Network link attribute: 0 slave, 1 master, 2 no link
    { "von", "SEGAMSB4", Sum::CRCXor, 0xdebdeb00, 0x08, 0x0c, 39, 0x00, 0x3c, true,
      { { 0x22, 0xff, { 1, 0, 1, 0 }, 0 } } },
  };
  // The other revisions and countries of the same cabinet keep the same record
  // (it is only changed where its checksum is right). Not the Deluxe cabinets
  // and Virtual-On's Relay.
  static const char *const versions[] = { "srallycb", "srallycc", "manxttc", "stccb", "stcca", "stcco", "indy500to",
    "overrevb", "overrevba", "vonu", "vonj" };
  const bool version = std::any_of(std::begin(versions), std::end(versions), [&](const char *name) { return game.name == name; });
  for (const LinkRecord &r : records)
    if (game.name == r.game || (version && game.parent == r.game))
      return &r;
  return nullptr;
}

static uint16_t RecordSum(CLinkedModel2::LinkRecord::Sum kind, uint32_t start, const uint8_t *data, size_t size)
{
  using Sum = CLinkedModel2::LinkRecord::Sum;
  if (kind == Sum::Bytes)
  {
    unsigned sum = 0;
    for (size_t i = 0; i < size; i++)
      sum += data[i];
    return uint16_t(sum);
  }
  if (kind == Sum::CRC)
  {
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; i++)
    {
      crc ^= uint16_t(data[i] << 8);
      for (int bit = 0; bit < 8; bit++)
        crc = uint16_t(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return uint16_t(~crc);
  }
  uint32_t crc = start;
  for (size_t i = 0; i < size; i++)
  {
    crc = (crc & 0xffffff00) + data[i];
    for (int bit = 0; bit < 8; bit++)
    {
      const bool top = crc & 0x80000000;
      crc <<= 1;
      if (top)
        crc = kind == Sum::CRCAdd ? crc + 0x10210000 : crc ^ 0x10210000;
    }
  }
  return uint16_t(crc >> 16);
}

static uint16_t LinkRecordSum(const CLinkedModel2::LinkRecord &r, const uint8_t *eeprom)
{
  return RecordSum(r.sum, r.start, eeprom + r.dataAt, r.dataSize);
}

static bool LinkRecordValid(const CLinkedModel2::LinkRecord &r, const uint8_t *eeprom)
{
  return (!r.magic || !memcmp(eeprom, r.magic, strlen(r.magic)))
    && LinkRecordSum(r, eeprom) == (eeprom[r.sumAt] | (eeprom[r.sumAt + 1] << 8));
}

static constexpr size_t EEPROM_SIZE = 0x80;

static void GetEEPROM(const C93C46 &eeprom, uint8_t *bytes)
{
  uint16_t words[EEPROM_SIZE / 2];
  eeprom.GetContents(words, EEPROM_SIZE / 2);
  for (size_t i = 0; i < EEPROM_SIZE; i++)
    bytes[i] = uint8_t(words[i / 2] >> (i % 2 * 8));
}

static void SetEEPROM(C93C46 &eeprom, const uint8_t *bytes)
{
  uint16_t words[EEPROM_SIZE / 2];
  for (size_t i = 0; i < EEPROM_SIZE / 2; i++)
    words[i] = uint16_t(bytes[i * 2] | (bytes[i * 2 + 1] << 8));
  eeprom.SetContents(words, EEPROM_SIZE / 2);
}

unsigned CLinkedModel2::MaxPlayers(const Game &game)
{
  // The 1993 version of Daytona USA has no code for the link
  const bool daytona = game.name == "daytona" || (game.parent == "daytona" && game.name != "daytona93");
  return game.platform == Game::PLATFORM_MODEL2 && (daytona || FindLinkRecord(game)) ? MAX_PLAYERS : 0;
}

// The number of machines in machine i's link, and the first of them
unsigned CLinkedModel2::LinkSize(size_t i) const
{
  return m_record && m_record->pairs ? std::min(2u, Players() - unsigned(i / 2 * 2)) : Players();
}

size_t CLinkedModel2::LinkFirst(size_t i) const
{
  return m_record && m_record->pairs ? i / 2 * 2 : 0;
}

// Every machine's settings record, set to its place in the link. The other
// settings must be the same in all, and are the first machine's. False if the
// game hasn't written the first machine's EEPROM yet.
bool CLinkedModel2::SetLinkSettings()
{
  if (m_record)
  {
    const LinkRecord &r = *m_record;
    uint8_t settings[EEPROM_SIZE];
    GetEEPROM(m_machines[0]->m_eeprom, settings);
    if (!LinkRecordValid(r, settings))
      return false;
    for (size_t i = 0; i < m_machines.size(); i++)
    {
      uint8_t bytes[EEPROM_SIZE];
      memcpy(bytes, settings, EEPROM_SIZE);
      for (const LinkRecord::Field &f : r.fields)
      {
        uint8_t value = uint8_t(f.values[i] + f.perPlayer * LinkSize(i));
        if (r.pairs && LinkSize(i) == 1)
          value = 2;   // (Virtual-On: no link)
        bytes[f.at] = uint8_t((bytes[f.at] & ~f.mask) | (value & f.mask));
      }
      const uint16_t sum = LinkRecordSum(r, bytes);
      bytes[r.sumAt] = uint8_t(sum);
      bytes[r.sumAt + 1] = uint8_t(sum >> 8);
      if (r.copyDistance)
        memcpy(bytes + r.copyFrom + r.copyDistance, bytes + r.copyFrom, r.copyDistance);
      SetEEPROM(m_machines[i]->m_eeprom, bytes);

      // Virtual-On reads its settings from backup RAM, which has them twice too
      if (r.pairs)
        for (size_t at : { 0x000, 0x20c })
        {
          uint8_t *copy = &m_machines[i]->m_backupRAM[at];
          if (memcmp(copy, "SEGA.AM#3.VRON", 14))
            continue;
          copy[0x28] = bytes[0x22];
          const uint16_t copySum = RecordSum(r.sum, r.start, copy + 0x16, 35);
          copy[0x14] = uint8_t(copySum);
          copy[0x15] = uint8_t(copySum >> 8);
        }
    }
    return true;
  }

  uint8_t record[RECORD_SIZE] = {};
  {
    const CModel2 &first = *m_machines[0];
    const uint8_t *copies[] = { &first.m_dpram[0x100], &first.m_backupRAM[0], &first.m_backupRAM[RECORD_SIZE] };
    auto valid = std::find_if(std::begin(copies), std::end(copies), RecordValid);
    if (valid != std::end(copies))
      memcpy(record, *valid, RECORD_SIZE);
    else
    {
      memcpy(record, s_defaultRecord, sizeof(s_defaultRecord));
      record[0x7c] = 2;
      if (first.GetGame().name == "daytonase")
      {
        // The Special Edition takes no other country than Japan
        record[0x06] = 3;
        record[0x0a] = 0;
        record[0x1a] = 2;
        record[0x1b] = 1;
        record[0x7c] = 1;
      }
    }
  }
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    record[0x0b] = i == 0 ? 1 : 2;
    record[0x0c] = uint8_t(i);
    const uint16_t crc = RecordCRC(record);
    record[0x08] = uint8_t(crc);
    record[0x09] = uint8_t(crc >> 8);
    CModel2 &m = *m_machines[i];
    memcpy(&m.m_backupRAM[0], record, RECORD_SIZE);
    memcpy(&m.m_backupRAM[RECORD_SIZE], record, RECORD_SIZE);
    memcpy(&m.m_dpram[0x100], record, RECORD_SIZE);
  }
  return true;
}

static std::string NVRAMBlock(size_t machine)
{
  return "Linked Model 2 NVRAM " + std::to_string(machine + 1);
}

static std::string EEPROMBlock(size_t machine)
{
  return "Linked Model 2 EEPROM " + std::to_string(machine + 1);
}

void CLinkedModel2::SaveNVRAM(CBlockFile *NVRAM)
{
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    CModel2 &m = *m_machines[i];
    NVRAM->NewBlock(NVRAMBlock(i), __FILE__);
    NVRAM->Write(m.m_backupRAM.data(), m.m_backupRAM.size());
    NVRAM->Write(&m.m_dpram[0x100], RECORD_SIZE);
    uint8_t eeprom[EEPROM_SIZE];
    GetEEPROM(m.m_eeprom, eeprom);
    NVRAM->NewBlock(EEPROMBlock(i), __FILE__);
    NVRAM->Write(eeprom, EEPROM_SIZE);
  }
  for (size_t i = 0; i < m_absentNVRAM.size(); i++)
  {
    const std::vector<uint8_t> &absent = m_absentNVRAM[i];
    NVRAM->NewBlock(NVRAMBlock(m_machines.size() + i), __FILE__);
    NVRAM->Write(absent.data(), absent.size() - EEPROM_SIZE);
    NVRAM->NewBlock(EEPROMBlock(m_machines.size() + i), __FILE__);
    NVRAM->Write(absent.data() + absent.size() - EEPROM_SIZE, EEPROM_SIZE);
  }
}

void CLinkedModel2::LoadNVRAM(CBlockFile *NVRAM)
{
  // The single machine's file, before the linked ones have one: every machine
  // starts as that one
  const bool linked = Result::OKAY == NVRAM->FindBlock(NVRAMBlock(0));
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    CModel2 &m = *m_machines[i];
    if (!linked)
      m.LoadNVRAM(NVRAM);
    else if (Result::OKAY == NVRAM->FindBlock(NVRAMBlock(i)))
    {
      NVRAM->Read(m.m_backupRAM.data(), m.m_backupRAM.size());
      NVRAM->Read(&m.m_dpram[0x100], RECORD_SIZE);
      uint8_t eeprom[EEPROM_SIZE];
      if (Result::OKAY == NVRAM->FindBlock(EEPROMBlock(i)))
      {
        NVRAM->Read(eeprom, EEPROM_SIZE);
        SetEEPROM(m.m_eeprom, eeprom);
      }
    }
    else   // saved with fewer players
      m.m_backupRAM = m_machines[0]->m_backupRAM;
  }
  m_absentNVRAM.clear();
  for (size_t i = m_machines.size(); i < MAX_PLAYERS && Result::OKAY == NVRAM->FindBlock(NVRAMBlock(i)); i++)
  {
    m_absentNVRAM.emplace_back(m_machines[0]->m_backupRAM.size() + RECORD_SIZE + EEPROM_SIZE, uint8_t(0xff));
    std::vector<uint8_t> &absent = m_absentNVRAM.back();
    NVRAM->Read(absent.data(), absent.size() - EEPROM_SIZE);
    if (Result::OKAY == NVRAM->FindBlock(EEPROMBlock(i)))
      NVRAM->Read(absent.data() + absent.size() - EEPROM_SIZE, EEPROM_SIZE);
  }
  m_linkSet = SetLinkSettings();
}

void CLinkedModel2::ClearNVRAM(void)
{
  m_absentNVRAM.clear();
  for (auto &m : m_machines)
    m->ClearNVRAM();
  m_linkSet = SetLinkSettings();
}

// The other players' controls: player 1's mappings on their own controller
// (made again when those change), and their coins, which the OSD layer and the
// mappings give as player 1's inputs' coins 2 to 4
void CLinkedModel2::PollInputs(void)
{
  if (!m_inputs)
    return;
  const Game &game = GetGame();
  for (size_t i = 0; i < m_moreInputs.size(); i++)
  {
    CInputs &inputs = *m_moreInputs[i];
    inputs.FollowPlayer1(*m_inputs, game, unsigned(i) + 2);
    inputs.PollGameInputs(game);
    CInput &coin = *m_inputs->coin[i + 1];
    if (coin.value)
      inputs.coin[0]->value = coin.value;
    coin.value = 0;   // (the first machine has a second coin slot)
  }
}

void CLinkedModel2::RunFrame(void)
{
  using Clock = std::chrono::steady_clock;
  auto us = [](Clock::duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); };
  const auto frameStart = Clock::now();

  // A new EEPROM: once the game has written its settings (and a second more),
  // they are set for the link and the machines start again
  if (!m_linkSet)
  {
    uint8_t eeprom[EEPROM_SIZE];
    GetEEPROM(m_machines[0]->m_eeprom, eeprom);
    if (!LinkRecordValid(*m_record, eeprom))
      m_settingsFrames = 0;
    else if (++m_settingsFrames > 60)
      Reset();
  }

  PollInputs();
  for (auto &w : m_workers)
    w->go.Post();
  m_machines[0]->RunBoardFrame();
  for (auto &w : m_workers)
    w->done.Wait();
  const auto boardsEnd = Clock::now();

  for (auto &m : m_machines)
  {
    m->m_comm.Deliver();
    m->RunExtraBoards();   // (the drive boards: the controllers' force feedback)
  }

  const bool soundThread = m_sound.thread.joinable();
  if (soundThread)
    m_sound.go.Post();
  else
    RunSoundFrame();
  const auto renderStart = Clock::now();
  RenderFrame();
  const auto renderEnd = Clock::now();
  if (soundThread)
    m_sound.done.Wait();
  const auto frameEnd = Clock::now();

  m_timings = CModel2::Timings();
  m_timings.i960 = us(boardsEnd - frameStart);   // (all machines' processors and tilemaps, side by side)
  m_timings.render = us(renderEnd - renderStart);
  m_timings.sound = us(frameEnd - renderEnd) + us(renderStart - boardsEnd);
  m_timings.frame = us(frameEnd - frameStart);
}

void CLinkedModel2::RunSoundFrame(void)
{
  m_voices.NextFrame();
  const float gain = CLinkedMix::Gain(m_machines.size());
  auto run = [&](auto member)
  {
    std::vector<typename std::remove_reference_t<decltype((*m_machines[0]).*member)>::pointer> others;
    for (size_t i = 1; i < m_machines.size(); i++)
      others.push_back(((*m_machines[i]).*member).get());
    ((*m_machines[0]).*member)->RunFrameWith(others, gain);
  };
  if (m_machines[0]->m_soundBoard)
    run(&CModel2::m_soundBoard);   // (with the Model 1 board some games add: CModel2::Model1SoundMixer)
  else if (m_machines[0]->m_m1SoundBoard)
    run(&CModel2::m_m1SoundBoard);
}

void CLinkedModel2::RenderFrame(void)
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

void CLinkedModel2::Reset(void)
{
  if (!m_linkSet)
    m_linkSet = SetLinkSettings();
  m_settingsFrames = 0;
  for (auto &m : m_machines)
    m->Reset();
}

void CLinkedModel2::AttachRenderers(IRender2D *Render2DPtr, IRender3D *Render3DPtr, SuperAA *superAA)
{
  m_render = dynamic_cast<CSplitRender *>(Render2DPtr);
  m_superAA = superAA;
  if (!m_render || m_render->Players() != Players())
  {
    ErrorLog("Model 2: the 2D renderer is not a split screen's for %u machines. Nothing will be drawn.", Players());
    m_render = nullptr;
    return;
  }
  for (unsigned i = 0; i < Players(); i++)
    m_machines[i]->AttachRenderers(m_render->Cell(i), Render3DPtr, nullptr);
}

Result CLinkedModel2::Init(const Game &game, const ROMSet &rom_set)
{
  for (auto &m : m_machines)
  {
    if (Result::OKAY != m->Init(game, rom_set))
      return Result::FAIL;
    m->m_softwareRender = false;   // (the split screen is drawn by the GPU)
  }
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    if (m_machines[i]->m_soundBoard)
      m_machines[i]->m_soundBoard->SetLinkedVoices(&m_voices, unsigned(i));
    if (m_machines[i]->m_m1SoundBoard)
      m_machines[i]->m_m1SoundBoard->SetLinkedVoices(&m_voices, unsigned(i));
  }
  m_record = FindLinkRecord(game);
  m_linkSet = SetLinkSettings();
  // Each sends to the one before it, the first to the last: the boards number
  // the ring from the master against that, and Super GT 24h takes the data to
  // come from the next car
  for (size_t i = 0; i < m_machines.size(); i++)
    m_machines[i]->m_comm.LinkTo(&m_machines[LinkFirst(i) + (i - LinkFirst(i) + LinkSize(i) - 1) % LinkSize(i)]->m_comm);

  try
  {
    for (size_t i = 1; i < m_machines.size(); i++)
    {
      m_workers.push_back(std::make_unique<Worker>());
      Worker *w = m_workers.back().get();
      CModel2 *m = m_machines[i].get();
      w->thread = Thread::Start("Model2Link" + std::to_string(i + 1), [this, w, m]
      {
        for (;;)
        {
          w->go.Wait();
          if (m_quit)
            return;
          m->RunBoardFrame();
          w->done.Post();
        }
      });
    }
    m_sound.thread = Thread::Start("Model2Sound", [this]
    {
      for (;;)
      {
        m_sound.go.Wait();
        if (m_quit)
          return;
        RunSoundFrame();
        m_sound.done.Post();
      }
    });
  }
  catch (const std::system_error &e)
  {
    return ErrorLog("Model 2: no thread for a linked machine (%s).", e.what());
  }
  InfoLog("Model 2: %u linked machines.", Players());
  return Result::OKAY;
}

void CLinkedModel2::Stop(void)
{
  m_quit = true;
  for (auto &w : m_workers)
    if (w->thread.joinable())
    {
      w->go.Post();
      w->thread.join();
    }
  if (m_sound.thread.joinable())
  {
    m_sound.go.Post();
    m_sound.thread.join();
  }
}

CLinkedModel2::CLinkedModel2(Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players)
  : m_inputs(inputs)
{
  players = std::clamp(players, 2u, MAX_PLAYERS);
  for (unsigned i = 0; i < players; i++)
  {
    if (i > 0 && inputs)
      m_moreInputs.push_back(std::make_unique<CInputs>(inputs->GetInputSystem()));
    CInputs *own = i == 0 || !inputs ? inputs : m_moreInputs.back().get();
    m_machines.push_back(std::make_unique<CModel2>(config, own, i == 0 ? outputs : nullptr));
    m_machines.back()->m_linked = true;
  }
}

CLinkedModel2::~CLinkedModel2(void)
{
  Stop();
}
