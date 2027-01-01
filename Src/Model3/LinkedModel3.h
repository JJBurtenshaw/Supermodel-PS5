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
 * LinkedModel3.h
 *
 * Header file for CLinkedModel3: two to four Model 3 machines running the same
 * game, linked through their net boards as linked cabinets are, on a split
 * screen (the LinkedPlayers option). The Model 3 counterpart of CLinkedModel2.
 *
 * Each machine is a complete CModel3 with its own controls, picture and
 * settings; they share the ROMs. A frame runs the main boards side by side,
 * one thread each, and the sound boards one after the other on another thread,
 * while the previous frame is drawn. Then, with nothing running, the net boards
 * exchange their data (CSimNetBoard::RunLocalFrame).
 *
 * The game links by the settings in each cabinet's EEPROM, so the linked
 * machines have an NVRAM file of their own (NVRAMName) with blocks for each;
 * the first time they start from the single machine's. Every machine gets the
 * first one's settings, but for its place in the link: the first is the
 * master. A game that hasn't set up its EEPROM yet does that first, and the
 * machines are then reset.
 */

#ifndef INCLUDED_LINKEDMODEL3_H
#define INCLUDED_LINKEDMODEL3_H

#include "Supermodel.h"
#include "Model3/IEmulator.h"
#include "Model3/Model3.h"
#include "OSD/Thread.h"
#include "Sound/LinkedVoices.h"
#include <memory>
#include <string>
#include <thread>
#include <vector>

class CModel3Split;
class CSimNetBoard;

class CLinkedModel3: public IEmulator
{
public:
  static constexpr unsigned MAX_PLAYERS = PPCCore::COUNT;

  // The most players of a game known to link this way, 0 for others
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
  bool PauseThreads(void) override { return true; }   // (nothing runs between frames)
  bool ResumeThreads(void) override { return true; }

  unsigned Players() const { return unsigned(m_machines.size()); }

  // The first machine, whose settings the others get when they are reset
  CModel3 &First() { return *m_machines[0]; }

  // The main boards' time is the slowest machine's, the others are all machines'
  const FrameTimings &GetTimings(void) const { return m_timings; }

  /*
   * CLinkedModel3(config, inputs, outputs, players):
   *
   * Parameters:
   *    inputs    Player 1's controls, polled by the caller. The others' are
   *              made here, from their mappings.
   *    outputs   The first machine's lamps. May be null.
   *    players   Number of machines, 2 to MAX_PLAYERS.
   */
  CLinkedModel3(Util::Config::Node &config, CInputs *inputs, COutputs *outputs, unsigned players);
  ~CLinkedModel3(void);

private:
  struct NVRAMImage
  {
    std::vector<uint8_t> backup;
    uint16_t eeprom[64];
  };

  void PollInputs(void);
  bool SetLinkSettings(void);
  void RunSoundFrame(void);
  void Stop(void);

  Util::Config::Node &m_config;
  CInputs *m_inputs;                                    // player 1's
  std::vector<std::unique_ptr<CInputs>> m_moreInputs;   // players 2 to 4's (before the machines, which use them)
  CLinkedVoices m_voices;   // (the music that they share, heard once)
  CLinkedSong   m_song;     // (for games whose cabinets choose their own)
  std::vector<std::unique_ptr<CModel3>> m_machines;
  std::vector<CSimNetBoard *> m_netBoards;
  std::vector<NVRAMImage> m_absentNVRAM;                // of the machines not playing, kept in the file
  CModel3Split *m_render = nullptr;
  SuperAA      *m_superAA = nullptr;
  FrameTimings m_timings = {};
  bool     m_linkSet = false;       // the settings in the EEPROMs are those for the link
  unsigned m_settingsFrames = 0;    // frames since the game set up its EEPROM

  // A thread for each machine, and one for the sound
  struct Worker
  {
    std::thread thread;
    Thread::Semaphore go, done;
  };
  std::vector<std::unique_ptr<Worker>> m_workers;
  Worker m_sound;
  bool m_quit = false;
};

#endif  // INCLUDED_LINKEDMODEL3_H
