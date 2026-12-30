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
 * LinkedModel2.h
 *
 * Header file for CLinkedModel2: two to four Model 2 machines running the same
 * game, linked through their communication boards as linked cabinets are, on a
 * split screen (the LinkedPlayers option). For Daytona USA and the games in
 * FindLinkRecord.
 *
 * Each machine is a complete CModel2 with its own controls (player n's are
 * player 1's mappings on controller n), picture and settings. A frame runs all
 * of them side by side, one thread each, and then hands on what their
 * communication boards sent (CModel2Comm::Deliver), so the result doesn't
 * depend on the threads' timing. The sound of all is mixed on another thread
 * while the frame is drawn.
 *
 * The game links by the settings in each cabinet's NVRAM, so the linked
 * machines have an NVRAM file of their own (NVRAMName) with a block for each;
 * the first time they start from the single machine's. As they start, each one
 * is set to its place in the link: the first is the master.
 */

#ifndef INCLUDED_LINKEDMODEL2_H
#define INCLUDED_LINKEDMODEL2_H

#include "Supermodel.h"
#include "Model3/IEmulator.h"
#include "Model2/Model2.h"
#include "OSD/Thread.h"
#include "Sound/LinkedVoices.h"
#include <memory>
#include <string>
#include <thread>
#include <vector>

class CSplitRender;

class CLinkedModel2: public IEmulator
{
public:
  static constexpr unsigned MAX_PLAYERS = 4;

  struct LinkRecord;   // where a game keeps its link settings

  // The most players of a game whose link settings are known, 0 for others
  static unsigned MaxPlayers(const Game &game);

  // IEmulator
  void SaveState(CBlockFile *) override {}
  void LoadState(CBlockFile *) override {}
  bool SupportsSaveStates(void) const override { return false; }
  void SaveNVRAM(CBlockFile *NVRAM) override;
  void LoadNVRAM(CBlockFile *NVRAM) override;
  void ClearNVRAM(void) override;
  std::string NVRAMName(void) const override { return GetGame().name + "-linked"; }
  void RunFrame(void) override;
  void RenderFrame(void) override;
  void Reset(void) override;
  const Game &GetGame(void) const override { return m_machines[0]->GetGame(); }
  void AttachRenderers(IRender2D *Render2DPtr, IRender3D *Render3DPtr, SuperAA *superAA) override;
  Result Init(const Game &game, const ROMSet &rom_set) override;
  bool PauseThreads(void) override { return true; }
  bool ResumeThreads(void) override { return true; }

  unsigned Players() const { return unsigned(m_machines.size()); }

  // The first machine's processors, and the whole frame's sound, drawing and time
  const CModel2::Timings &GetTimings(void) const { return m_timings; }

  /*
   * CLinkedModel2(config, inputs, outputs, players):
   *
   * Parameters:
   *    inputs    Player 1's controls, polled by the caller. The others' are
   *              made here, from their mappings.
   *    outputs   The first machine's lamps. May be null.
   *    players   Number of machines, 2 to MAX_PLAYERS.
   */
  CLinkedModel2(Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players);
  ~CLinkedModel2(void);

private:
  void PollInputs(void);
  bool SetLinkSettings(void);
  static const LinkRecord *FindLinkRecord(const Game &game);
  unsigned LinkSize(size_t i) const;
  size_t LinkFirst(size_t i) const;
  void RunSoundFrame(void);
  void Stop(void);

  CInputs *m_inputs;                                    // player 1's
  std::vector<std::unique_ptr<CInputs>> m_moreInputs;   // players 2 to 4's (before the machines, which use them)
  CLinkedVoices m_voices;   // (the music that they share, heard once)
  std::vector<std::unique_ptr<CModel2>> m_machines;
  std::vector<std::vector<uint8_t>> m_absentNVRAM;      // of the machines not playing, kept in the file
  CSplitRender *m_render = nullptr;
  SuperAA      *m_superAA = nullptr;
  CModel2::Timings m_timings;
  const LinkRecord *m_record = nullptr;   // null: Daytona USA
  bool m_linkSet = false;                 // the machines' settings are the link's
  unsigned m_settingsFrames = 0;

  // A thread for each machine but the first (which runs on the caller's), and
  // one for the sound
  struct Worker
  {
    std::thread thread;
    Thread::Semaphore go, done;
  };
  std::vector<std::unique_ptr<Worker>> m_workers;
  Worker m_sound;
  bool m_quit = false;
};

#endif  // INCLUDED_LINKEDMODEL2_H
