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

bool CLinkedModel2::Supports(const Game &game)
{
  return game.platform == Game::PLATFORM_MODEL2 && game.name == "daytona";
}

// Every machine's settings record, set to its place in the link. The other
// settings must be the same in all, and are the first machine's.
void CLinkedModel2::SetLinkSettings()
{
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
}

static std::string NVRAMBlock(size_t machine)
{
  return "Linked Model 2 NVRAM " + std::to_string(machine + 1);
}

void CLinkedModel2::SaveNVRAM(CBlockFile *NVRAM)
{
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    CModel2 &m = *m_machines[i];
    NVRAM->NewBlock(NVRAMBlock(i), __FILE__);
    NVRAM->Write(m.m_backupRAM.data(), m.m_backupRAM.size());
    NVRAM->Write(&m.m_dpram[0x100], RECORD_SIZE);
  }
  for (size_t i = 0; i < m_absentNVRAM.size(); i++)
  {
    NVRAM->NewBlock(NVRAMBlock(m_machines.size() + i), __FILE__);
    NVRAM->Write(m_absentNVRAM[i].data(), m_absentNVRAM[i].size());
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
    }
    else   // saved with fewer players
      m.m_backupRAM = m_machines[0]->m_backupRAM;
  }
  m_absentNVRAM.clear();
  for (size_t i = m_machines.size(); i < MAX_PLAYERS && Result::OKAY == NVRAM->FindBlock(NVRAMBlock(i)); i++)
  {
    m_absentNVRAM.emplace_back(m_machines[0]->m_backupRAM.size() + RECORD_SIZE);
    NVRAM->Read(m_absentNVRAM.back().data(), m_absentNVRAM.back().size());
  }
  SetLinkSettings();
}

void CLinkedModel2::ClearNVRAM(void)
{
  m_absentNVRAM.clear();
  for (auto &m : m_machines)
    m->ClearNVRAM();
  SetLinkSettings();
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
  std::vector<CModel1SoundBoard *> others;
  for (size_t i = 1; i < m_machines.size(); i++)
    if (m_machines[i]->m_m1SoundBoard)
      others.push_back(m_machines[i]->m_m1SoundBoard.get());
  // Quieter with more machines: in a race they play the same music, which
  // adds up fully, over engines that don't
  if (m_machines[0]->m_m1SoundBoard)
    m_machines[0]->m_m1SoundBoard->RunFrameWith(others, std::pow(float(m_machines.size()), -0.75f));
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
  SetLinkSettings();
  for (size_t i = 0; i < m_machines.size(); i++)
    m_machines[i]->m_comm.LinkTo(&m_machines[(i + 1) % m_machines.size()]->m_comm);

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
