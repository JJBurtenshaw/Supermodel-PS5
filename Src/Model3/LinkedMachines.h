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
 * LinkedMachines.h
 *
 * CLinkedMachines: several machines of a kind running the same game, linked
 * through their communication boards as linked cabinets are, on a split screen
 * (the LinkedPlayers option). The base of CLinkedModel1 and CLinkedSystem32;
 * CLinkedModel2 came first and has its own version of the same.
 *
 * A frame runs all the machines side by side, one thread each, and then hands
 * on what their communication boards sent (Deliver()), so the result doesn't
 * depend on the threads' timing. The sound of all is mixed on another thread
 * while the frame is drawn.
 *
 * The linked machines have an NVRAM file of their own (NVRAMName) with a block
 * for each; the first time they start from the single machine's. As they
 * start, each one's link settings are set to its place in the link. If the
 * game hasn't written its settings yet, that waits until it has, and the
 * machines start again.
 */

#ifndef INCLUDED_LINKEDMACHINES_H
#define INCLUDED_LINKEDMACHINES_H

#include "Supermodel.h"
#include "Model3/IEmulator.h"
#include "Inputs/Inputs.h"
#include "OSD/Logger.h"
#include "OSD/Thread.h"
#include "BlockFile.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

class COutputs;

// The checksum of the settings records of Sega's games of the time: CRC-16
// (polynomial 1021) in the upper half of 32 bits, the bytes put in below it
inline uint16_t LinkRecordCRC(uint32_t start, const uint8_t *data, size_t size)
{
  uint32_t crc = start;
  for (size_t i = 0; i < size; i++)
  {
    crc = (crc & 0xffffff00) + data[i];
    for (int bit = 0; bit < 8; bit++)
      crc = crc & 0x80000000 ? (crc << 1) ^ 0x10210000 : crc << 1;
  }
  return uint16_t(crc >> 16);
}

template <class Machine>
class CLinkedMachines: public IEmulator
{
public:
  static constexpr unsigned MAX_PLAYERS = 4;

  struct Timings { uint64_t boards = 0, sound = 0, render = 0, frame = 0; };   // microseconds

  void SaveState(CBlockFile *) override {}
  void LoadState(CBlockFile *) override {}
  bool SupportsSaveStates(void) const override { return false; }
  std::string NVRAMName(void) const override { return GetGame().name + "-linked"; }
  const Game &GetGame(void) const override { return m_machines[0]->GetGame(); }
  bool PauseThreads(void) override { return true; }
  bool ResumeThreads(void) override { return true; }

  unsigned Players() const { return m_players; }
  const Timings &GetTimings(void) const { return m_timings; }

  void SaveNVRAM(CBlockFile *NVRAM) override
  {
    for (size_t i = 0; i < m_machines.size() + m_absentNVRAM.size(); i++)
    {
      const std::vector<uint8_t> bytes = i < m_machines.size() ? GetNVRAM(*m_machines[i]) : m_absentNVRAM[i - m_machines.size()];
      NVRAM->NewBlock(NVRAMBlock(i), __FILE__);
      NVRAM->Write(bytes.data(), uint32_t(bytes.size()));
    }
  }

  void LoadNVRAM(CBlockFile *NVRAM) override
  {
    // The single machine's file, before the linked ones have one: every
    // machine starts as that one
    const bool linked = Result::OKAY == NVRAM->FindBlock(NVRAMBlock(0));
    m_absentNVRAM.clear();
    if (!linked)
      for (auto &m : m_machines)
        m->LoadNVRAM(NVRAM);
    else
    {
      const std::vector<uint8_t> size = GetNVRAM(*m_machines[0]);
      for (size_t i = 0; i < MAX_PLAYERS && Result::OKAY == NVRAM->FindBlock(NVRAMBlock(i)); i++)
      {
        std::vector<uint8_t> bytes(size.size());
        NVRAM->Read(bytes.data(), uint32_t(bytes.size()));
        if (i < m_machines.size())
          SetNVRAM(*m_machines[i], bytes);
        else
          m_absentNVRAM.push_back(std::move(bytes));   // (of the machines not playing, kept in the file)
      }
    }
    m_linkSet = SetLinkSettings();
  }

  void ClearNVRAM(void) override
  {
    m_absentNVRAM.clear();
    for (auto &m : m_machines)
      m->ClearNVRAM();
    m_linkSet = SetLinkSettings();
  }

  void Reset(void) override
  {
    if (!m_linkSet && (m_linkSet = SetLinkSettings()))
      for (auto &m : m_machines)
        ClearRAM(*m);   // (else F1 Super Lap writes back the settings it had)
    m_settingsFrames = 0;
    for (auto &m : m_machines)
      m->Reset();
  }

  void RunFrame(void) override
  {
    using Clock = std::chrono::steady_clock;
    auto us = [](Clock::duration d) { return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(d).count()); };
    const auto frameStart = Clock::now();

    // Once the game has written its settings (and a second more), they are
    // set for the link and the machines start again
    if (!m_linkSet)
    {
      std::vector<uint8_t> bytes = GetNVRAM(*m_machines[0]);
      if (!LinkSettings(bytes, 0))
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
    for (auto &m : m_machines)
      m->m_comm.Deliver();
    const auto boardsEnd = Clock::now();

    m_sound.go.Post();
    RenderFrame();
    const auto renderEnd = Clock::now();
    m_sound.done.Wait();
    const auto frameEnd = Clock::now();

    m_timings.boards = us(boardsEnd - frameStart);
    m_timings.render = us(renderEnd - boardsEnd);
    m_timings.sound = us(frameEnd - renderEnd);   // (what it took longer than the drawing)
    m_timings.frame = us(frameEnd - frameStart);
  }

  ~CLinkedMachines(void)
  {
    Stop();
  }

protected:
  /*
   * CLinkedMachines(system, config, inputs, outputs, players, seats):
   *
   * Parameters:
   *    system    The machines' name, for the log and the NVRAM blocks.
   *    inputs    Player 1's controls, polled by the caller. The others' are
   *              made here, from their mappings.
   *    outputs   The first machine's lamps. May be null.
   *    players   Number of players, to MAX_PLAYERS.
   *    seats     Players on each machine.
   */
  CLinkedMachines(const std::string &system, Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players, unsigned seats)
    : m_system(system), m_players(players), m_inputs(inputs)
  {
    for (unsigned i = 1; i < (players + seats - 1) / seats * seats && inputs; i++)
      m_moreInputs.push_back(std::make_unique<CInputs>(inputs->GetInputSystem()));
    for (unsigned i = 0; i < (players + seats - 1) / seats; i++)
      m_machines.push_back(std::make_unique<Machine>(config, PlayerInputs(i * seats), i == 0 ? outputs : nullptr));
  }

  CInputs *PlayerInputs(unsigned player) const
  {
    return player == 0 || !m_inputs ? m_inputs : m_moreInputs[player - 1].get();
  }

  // A machine's NVRAM as bytes
  virtual std::vector<uint8_t> GetNVRAM(const Machine &machine) const = 0;
  virtual void SetNVRAM(Machine &machine, const std::vector<uint8_t> &bytes) const = 0;

  // Sets machine i's place in the link in the NVRAM's settings; false if the
  // game hasn't written them
  virtual bool LinkSettings(std::vector<uint8_t> &bytes, size_t i) const = 0;

  // The work RAM as at power on
  virtual void ClearRAM(Machine &machine) const = 0;

  // A frame of all the machines' sound, mixed at that gain
  virtual void RunSoundFrame(float gain) = 0;

  // Joins the machines (each made and initialised) in rings of linkSize and
  // starts their threads
  Result Start(size_t linkSize)
  {
    // Each sends to the one before it, the first to the last, as CLinkedModel2's
    const size_t count = m_machines.size();
    for (size_t i = 0; i < count; i++)
    {
      const size_t first = i / linkSize * linkSize, size = std::min(linkSize, count - first);
      m_machines[i]->m_comm.LinkTo(&m_machines[first + (i - first + size - 1) % size]->m_comm);
    }
    m_linkSet = SetLinkSettings();
    try
    {
      for (size_t i = 1; i < count; i++)
      {
        m_workers.push_back(std::make_unique<Worker>());
        Machine *m = m_machines[i].get();
        Run(*m_workers.back(), "CabinetLink" + std::to_string(i + 1), [m] { m->RunBoardFrame(); });
      }
      // Quieter with more machines: in a race they play the same music, which
      // adds up fully, over engines that don't
      const float gain = std::pow(float(count), -0.75f);
      Run(m_sound, "CabinetSound", [this, gain] { RunSoundFrame(gain); });
    }
    catch (const std::system_error &e)
    {
      return ErrorLog("%s: no thread for a linked machine (%s).", m_system.c_str(), e.what());
    }
    InfoLog("%s: %u players on %u linked machine(s).", m_system.c_str(), m_players, unsigned(count));
    return Result::OKAY;
  }

  // Ends the threads: the first thing in the destructors
  void Stop(void)
  {
    m_quit = true;
    for (auto &w : m_workers)
      End(*w);
    End(m_sound);
  }

  std::string m_system;
  unsigned m_players;
  CInputs *m_inputs;                                    // player 1's
  std::vector<std::unique_ptr<CInputs>> m_moreInputs;   // the other players' (before the machines, which use them)
  std::vector<std::unique_ptr<Machine>> m_machines;

private:
  // A thread that runs a function each time it is asked
  struct Worker
  {
    std::thread thread;
    Thread::Semaphore go, done;
  };

  template <class F>
  void Run(Worker &w, const std::string &name, F work)
  {
    w.thread = Thread::Start(name, [this, &w, work]
    {
      for (;;)
      {
        w.go.Wait();
        if (m_quit)
          return;
        work();
        w.done.Post();
      }
    });
  }

  void End(Worker &w)
  {
    if (!w.thread.joinable())
      return;
    w.go.Post();
    w.thread.join();
  }

  std::string NVRAMBlock(size_t machine) const
  {
    return "Linked " + m_system + " NVRAM " + std::to_string(machine + 1);
  }

  // Every machine's place in the link. The other settings must be the same in
  // all, and are the first machine's
  bool SetLinkSettings(void)
  {
    const std::vector<uint8_t> first = GetNVRAM(*m_machines[0]);
    for (size_t i = 0; i < m_machines.size(); i++)
    {
      std::vector<uint8_t> settings = first;
      if (!LinkSettings(settings, i))
        return false;
      SetNVRAM(*m_machines[i], MergeNVRAM(GetNVRAM(*m_machines[i]), settings));
    }
    return true;
  }

  // What to keep of a machine's own NVRAM (its records); all of it is the first's by default
  virtual std::vector<uint8_t> MergeNVRAM(const std::vector<uint8_t> &own, const std::vector<uint8_t> &settings) const
  {
    (void) own;
    return settings;
  }

  // The other players' controls: player 1's mappings on their own controller
  // (made again when those change), and their coins, which the OSD layer and
  // the mappings give as player 1's inputs' coins 2 to 4
  void PollInputs(void)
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

  std::vector<std::vector<uint8_t>> m_absentNVRAM;
  bool m_linkSet = false;                 // the machines' settings are the link's
  unsigned m_settingsFrames = 0;
  Timings m_timings;
  std::vector<std::unique_ptr<Worker>> m_workers;
  Worker m_sound;
  bool m_quit = false;
};

#endif  // INCLUDED_LINKEDMACHINES_H
