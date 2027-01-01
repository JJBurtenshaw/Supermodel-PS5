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
 * LinkedModel3.cpp
 *
 * Implementation of CLinkedModel3. See LinkedModel3.h.
 */

#include "Model3/LinkedModel3.h"
#include "Model3/SimNetBoard.h"
#include "Graphics/Model3Split.h"
#include "Graphics/SuperAA.h"
#include "Inputs/Inputs.h"
#include "OSD/Logger.h"
#include "OSD/Video.h"
#include "BlockFile.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <system_error>

static constexpr size_t BACKUP_SIZE = 0x20000;
static constexpr unsigned EEPROM_WORDS = 64;

unsigned CLinkedModel3::MaxPlayers(const Game &game)
{
  // Every version of these games whose link settings are known
  static const char *const names[] = { "daytona2", "scud", "srally2", "harley", "skichamp", "spikeout", "spikeofe",
    "lemans24", "dirtdvls", "von2" };
  const std::string &family = game.parent.empty() ? game.name : game.parent;
  return game.platform == Game::PLATFORM_MODEL3 && game.netboard_present && NvramSettings::StandaloneLink(&game)
    && std::any_of(std::begin(names), std::end(names), [&](const char *name) { return family == name; }) ? MAX_PLAYERS : 0;
}

// Gives every machine the first one's settings and its own place in the link.
// False if the game hasn't set up the first machine's EEPROM yet.
bool CLinkedModel3::SetLinkSettings(void)
{
  uint16_t settings[EEPROM_WORDS];
  m_machines[0]->EEPROM.GetContents(settings, EEPROM_WORDS);
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    CModel3 &m = *m_machines[i];
    // Most games have a link mode and a car or cabinet number; Virtual On 2 has
    // seats, Sega Rally 2 one setting for both, and Spikeout no number
    const std::string number = std::to_string(i + 1);
    const std::string rally = (i == 0 ? "master_car_" : "slave_car_") + number;
    const std::string seat = std::string("seat_") + char('a' + i);
    auto supported = [&m](NvramSettings::Setting setting, std::initializer_list<const char *> keys) -> const char *
    {
      for (const char *key : keys)
        if (NvramSettings::IsValueSupported(&m.GetGame(), setting, key))
          return key;
      return nullptr;
    };
    NvramSettings::Selection selection;
    selection.values[unsigned(NvramSettings::Setting::LinkMode)] =
      supported(NvramSettings::Setting::LinkMode, { i == 0 ? "master" : "slave", rally.c_str() });
    selection.values[unsigned(NvramSettings::Setting::LinkId)] =
      supported(NvramSettings::Setting::LinkId, { number.c_str(), seat.c_str() });
    uint16_t words[EEPROM_WORDS];
    std::copy(std::begin(settings), std::end(settings), words);
    const NvramSettings::ApplyResult result = NvramSettings::Apply(m.GetGame(), words, m.backupRAM, BACKUP_SIZE, selection);
    if (result != NvramSettings::ApplyResult::Changed && result != NvramSettings::ApplyResult::Unchanged)
      return false;
    m.EEPROM.SetContents(words, EEPROM_WORDS);
  }
  return true;
}

static std::string BackupBlock(size_t machine)
{
  return "Linked Model 3 backup RAM " + std::to_string(machine + 1);
}

static std::string EEPROMBlock(size_t machine)
{
  return "Linked Model 3 EEPROM " + std::to_string(machine + 1);
}

void CLinkedModel3::SaveNVRAM(CBlockFile *NVRAM)
{
  auto save = [NVRAM](size_t i, const uint8_t *backup, const uint16_t *eeprom)
  {
    NVRAM->NewBlock(BackupBlock(i), __FILE__);
    NVRAM->Write(backup, BACKUP_SIZE);
    NVRAM->NewBlock(EEPROMBlock(i), __FILE__);
    NVRAM->Write(eeprom, EEPROM_WORDS * sizeof(uint16_t));
  };
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    uint16_t words[EEPROM_WORDS];
    m_machines[i]->EEPROM.GetContents(words, EEPROM_WORDS);
    save(i, m_machines[i]->backupRAM, words);
  }
  for (size_t i = 0; i < m_absentNVRAM.size(); i++)
    save(m_machines.size() + i, m_absentNVRAM[i].backup.data(), m_absentNVRAM[i].eeprom);
}

void CLinkedModel3::LoadNVRAM(CBlockFile *NVRAM)
{
  auto load = [NVRAM](size_t i, uint8_t *backup, uint16_t *eeprom)
  {
    if (Result::OKAY != NVRAM->FindBlock(BackupBlock(i)))
      return false;
    NVRAM->Read(backup, BACKUP_SIZE);
    if (Result::OKAY != NVRAM->FindBlock(EEPROMBlock(i)))
      return false;
    NVRAM->Read(eeprom, EEPROM_WORDS * sizeof(uint16_t));
    return true;
  };

  // The single machine's file, before the linked ones have one: every machine
  // starts as that one
  const bool linked = Result::OKAY == NVRAM->FindBlock(BackupBlock(0));
  for (size_t i = 0; i < m_machines.size(); i++)
  {
    CModel3 &m = *m_machines[i];
    uint16_t words[EEPROM_WORDS];
    if (!linked)
      m.LoadNVRAM(NVRAM);
    else if (load(i, m.backupRAM, words))
      m.EEPROM.SetContents(words, EEPROM_WORDS);
    else if (i > 0)   // saved with fewer players
      std::copy_n(m_machines[0]->backupRAM, BACKUP_SIZE, m.backupRAM);
  }
  m_absentNVRAM.clear();
  for (size_t i = m_machines.size(); i < MAX_PLAYERS; i++)
  {
    NVRAMImage image;
    image.backup.resize(BACKUP_SIZE);
    if (!load(i, image.backup.data(), image.eeprom))
      break;
    m_absentNVRAM.push_back(std::move(image));
  }
}

void CLinkedModel3::ClearNVRAM(void)
{
  m_absentNVRAM.clear();
  for (auto &m : m_machines)
    m->ClearNVRAM();
}

// The other players' controls: player 1's mappings on their own controller
// (made again when those change), and their coins, which the OSD layer and the
// mappings give as player 1's inputs' coins 2 to 4
void CLinkedModel3::PollInputs(void)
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

void CLinkedModel3::RunFrame(void)
{
  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::duration d) { return UINT32(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()); };
  const auto start = Clock::now();

  // A new EEPROM: once the game has written its settings (and a second more),
  // they are set for the link and the machines start again
  if (!m_linkSet)
  {
    uint16_t words[EEPROM_WORDS];
    m_machines[0]->EEPROM.GetContents(words, EEPROM_WORDS);
    NvramSettings::Selection none;
    const NvramSettings::ApplyResult result = NvramSettings::Apply(GetGame(), words, m_machines[0]->backupRAM, BACKUP_SIZE, none);
    if (result != NvramSettings::ApplyResult::Unchanged)
      m_settingsFrames = 0;
    else if (++m_settingsFrames > 60)
      Reset();
  }

  PollInputs();

  const bool threads = !m_workers.empty();
  if (threads)
  {
    for (auto &w : m_workers)
      w->go.Post();
    m_sound.go.Post();
  }
  else
  {
    for (auto &m : m_machines)
      m->RunLinkedBoards();
    RunSoundFrame();
  }
  const auto renderStart = Clock::now();
  RenderFrame();
  const auto renderEnd = Clock::now();
  if (threads)
  {
    for (auto &w : m_workers)
      w->done.Wait();
    m_sound.done.Wait();
  }

  // Nothing runs now
  for (auto &m : m_machines)
    m->SyncGPUs();
  CSimNetBoard::RunLocalFrame(m_netBoards);
  m_song.NextFrame();
  for (auto &m : m_machines)
    m->SoundBoard.JoinLinkedSong();

  m_timings.ppcTicks = 0;
  for (auto &m : m_machines)
    m_timings.ppcTicks = std::max(m_timings.ppcTicks, m->timings.ppcTicks);
  m_timings.renderTicks = ms(renderEnd - renderStart);
  m_timings.frameTicks = ms(Clock::now() - start);
  m_timings.frameId++;
}

void CLinkedModel3::RunSoundFrame(void)
{
  const auto start = std::chrono::steady_clock::now();
  std::vector<CSoundBoard *> others;
  for (size_t i = 1; i < m_machines.size(); i++)
    others.push_back(&m_machines[i]->SoundBoard);
  m_voices.NextFrame();
  m_machines[0]->SoundBoard.RunFrameWith(others, CLinkedMix::Gain(m_machines.size()));
  m_timings.sndTicks = UINT32(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

void CLinkedModel3::RenderFrame(void)
{
  if (BeginFrameVideo() && m_render)
  {
    for (unsigned i = 0; i < Players(); i++)
    {
      m_render->BeginCell(i);
      m_machines[i]->DrawFrame();
      m_render->EndCell(i);
    }
    if (m_superAA)
      m_superAA->Draw();
  }
  EndFrameVideo();
}

void CLinkedModel3::Reset(void)
{
  m_linkSet = SetLinkSettings();
  m_settingsFrames = 0;
  m_song.Reset();
  for (auto &m : m_machines)
    m->Reset();
}

void CLinkedModel3::AttachRenderers(IRender2D *Render2DPtr, IRender3D *, SuperAA *superAA)
{
  m_render = dynamic_cast<CModel3Split *>(Render2DPtr);
  m_superAA = superAA;
  if (!m_render || m_render->Players() != Players())
  {
    ErrorLog("Model 3: the renderer is not a split screen's for %u machines. Nothing will be drawn.", Players());
    m_render = nullptr;
    return;
  }
  for (unsigned i = 0; i < Players(); i++)
    m_machines[i]->AttachRenderers(m_render->Cell2D(i), m_render->Cell3D(i), nullptr);
}

Result CLinkedModel3::Init(const Game &game, const ROMSet &rom_set)
{
  for (auto &m : m_machines)
  {
    if (Result::OKAY != m->Init(game, rom_set))
      return Result::FAIL;
    m->SoundBoard.SetLinkedVoices(&m_voices, unsigned(m_netBoards.size()));
    if (game.name == "harley" || game.parent == "harley")
      m->SoundBoard.SetLinkedSong(&m_song, unsigned(m_netBoards.size()));
    m_netBoards.push_back(static_cast<CSimNetBoard *>(m->NetBoard));   // (a linked machine's always is one)
  }

  // The drawing runs beside the boards, on copies of the video memory
  if (m_config["MultiThreaded"].ValueAs<bool>() && m_config["GPUMultiThreaded"].ValueAs<bool>())
  {
    try
    {
      for (size_t i = 0; i < m_machines.size(); i++)
      {
        m_workers.push_back(std::make_unique<Worker>());
        Worker *w = m_workers.back().get();
        CModel3 *m = m_machines[i].get();
        w->thread = Thread::Start("Model3Link" + std::to_string(i + 1), [this, w, m]
        {
          for (;;)
          {
            w->go.Wait();
            if (m_quit)
              return;
            m->RunLinkedBoards();
            w->done.Post();
          }
        });
      }
      m_sound.thread = Thread::Start("Model3Sound", [this]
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
      return ErrorLog("Model 3: no thread for a linked machine (%s).", e.what());
    }
  }
  InfoLog("Model 3: %u linked machines.", Players());
  return Result::OKAY;
}

void CLinkedModel3::Stop(void)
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

CLinkedModel3::CLinkedModel3(Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players)
  : m_config(config),
    m_inputs(inputs)
{
  players = std::clamp(players, 2u, MAX_PLAYERS);
  for (unsigned i = 0; i < players; i++)
  {
    if (i > 0 && inputs)
      m_moreInputs.push_back(std::make_unique<CInputs>(inputs->GetInputSystem()));
    CInputs *own = i == 0 || !inputs ? inputs : m_moreInputs.back().get();
    m_machines.push_back(std::make_unique<CModel3>(config, own, i == 0 ? outputs : nullptr, nullptr, i));
    m_machines.back()->m_linked = true;
    if (i > 0)
      m_machines.back()->m_romOwner = m_machines[0].get();
  }
}

CLinkedModel3::~CLinkedModel3(void)
{
  Stop();
  // The first machine has the ROMs, so it goes last
  while (!m_machines.empty())
    m_machines.pop_back();
}
