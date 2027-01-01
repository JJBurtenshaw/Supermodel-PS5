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
 * LinkedVoices.h
 *
 * One of each note for linked cabinets on a split screen. Every machine plays
 * the same music, a frame or two apart, and the sum of such copies loses the
 * frequencies where they cancel: a hollow sound. The machines' sound chips
 * report the notes they start here, and one that another machine started just
 * before isn't heard (the chip still plays it, so nothing else changes). Two
 * notes that part later, such as engines that idled together, are both heard
 * from then on.
 *
 * A player who joins later starts the select music from the top, so the same
 * song plays twice, seconds apart. Most of that machine's notes then follow
 * another's at one distance (Follow), and those are heard once too, from the
 * machine that is ahead.
 *
 * The boards may run on their own threads. NextFrame is called between frames.
 */

#ifndef INCLUDED_LINKEDVOICES_H
#define INCLUDED_LINKEDVOICES_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

class CLinkedVoices
{
public:
  // What a chip keeps for each of its voices
  struct Voice
  {
    int   note = -1;        // its note here, -1 none
    int   twin = -1;        // the heard note it's a copy of, -1 none (it's heard)
    int   pitchApart = 0;   // frames that the two have differed
    int   levelApart = 0;
    bool  follows = false;  // not heard because its machine follows another (below)
    unsigned machine = 0;
    float gain = 1.0f;      // for chips that fade a voice in

    bool Heard() const { return twin < 0 && !follows; }
    // The gain for one more sample
    float NextGain()
    {
      gain += ((Heard() ? 1.0f : 0.0f) - gain) * 0.005f;
      return gain;
    }
  };

  void NextFrame()
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_frame++;
  }

  // A voice starts a note. sound: what it plays (the same in every machine for
  // the same instrument); level: its attenuation, 0.375 dB each.
  void Start(Voice &v, unsigned machine, uint64_t sound, uint32_t pitch, int level)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    End(v);
    v = Voice();
    v.machine = machine;
    const bool follows = Follow(machine, sound * 0x9e3779b97f4a7c15ULL ^ pitch);

    int free = -1;
    for (int i = 0; i < int(m_notes.size()); i++)
    {
      Note &n = m_notes[i];
      if (n.ended && m_frame - n.end > 2 * WINDOW)
      {
        free = i;
        continue;
      }
      if (n.machine != machine && n.heard && n.sound == sound && m_frame - n.start <= WINDOW && !(n.copies & (1u << machine)) &&
        HadPitch(n, pitch) && (v.twin < 0 || n.start < m_notes[v.twin].start))
        v.twin = i;
    }
    if (free < 0)
    {
      free = int(m_notes.size());
      m_notes.emplace_back();
    }
    if (v.twin >= 0)
      m_notes[v.twin].copies |= 1u << machine;
    else
      v.follows = follows;

    Note &n = m_notes[free];
    n = Note();
    n.sound = sound;
    n.machine = machine;
    n.start = m_frame;
    n.heard = v.Heard();
    n.level = level;
    std::fill(std::begin(n.pitches), std::end(n.pitches), pitch);
    v.note = free;
    v.gain = n.heard ? 1.0f : 0.0f;
  }

  void Stop(Voice &v)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    End(v);
  }

  // Once a frame for each voice that has started a note
  void Update(Voice &v, uint32_t pitch, int level)
  {
    if (v.note < 0)
      return;
    std::lock_guard<std::mutex> lock(m_mutex);
    Note &n = m_notes[v.note];
    n.pitches[m_frame % WINDOW] = pitch;
    n.level = level;
    if (v.follows && m_machines[v.machine].leader < 0)
    {
      v.follows = false;
      n.heard = true;
    }
    if (v.twin < 0)
      return;
    const Note &twin = m_notes[v.twin];
    v.pitchApart = HadPitch(twin, pitch) ? 0 : v.pitchApart + 1;
    v.levelApart = level + 16 >= twin.level ? 0 : v.levelApart + 1;
    if (v.pitchApart >= 3 || v.levelApart > WINDOW || (twin.ended && m_frame - twin.end > WINDOW))
    {
      v.twin = -1;
      n.heard = true;
    }
  }

private:
  static constexpr int WINDOW = 10;   // frames that the machines may be apart

  // Machines further apart. Each one's latest notes are compared with the
  // others' of the last minute: how many of them another machine played a given
  // number of frames before.
  static constexpr unsigned MACHINES = 4;
  static constexpr int MAX_LAG = 3600;
  static constexpr int LATEST = 32;         // notes
  static constexpr int FOLLOWS = 16;        // as many of them alike: the same song
  static constexpr int FOLLOWS_STILL = 10;
  static constexpr int ACTIVE = 120;        // frames that tell if a machine still plays music

  struct Machine
  {
    std::unordered_map<uint64_t, std::deque<int64_t>> starts;   // of each sound and pitch
    std::deque<std::pair<int64_t, uint64_t>> history;           // the same in order
    struct Other
    {
      std::vector<uint8_t> alike;                 // by frames apart, of the latest notes
      std::deque<std::vector<uint16_t>> latest;   // where each of these counts in "alike"
    } others[MACHINES];
    int leader = -1, lag = 0;                     // the machine that it follows, -1 none

    int Alike(unsigned other, int apart) const
    {
      const std::vector<uint8_t> &alike = others[other].alike;
      return apart >= 0 && apart < int(alike.size()) ? alike[apart] : 0;
    }
    // (a note can be a frame early or late)
    int AlikeAround(unsigned other, int apart) const { return Alike(other, apart - 1) + Alike(other, apart) + Alike(other, apart + 1); }
  };

  int NotesLately(const Machine &m) const
  {
    int count = 0;
    for (auto it = m.history.rbegin(); it != m.history.rend() && m_frame - it->first <= ACTIVE; ++it)
      count++;
    return count;
  }

  // The same song less than WINDOW apart in either direction, which Start handles
  int AlikeNear(unsigned a, unsigned b) const
  {
    auto alike = [&](int apart)
    {
      return (apart >= 0 ? m_machines[a].Alike(b, apart) : 0) + (apart <= 0 ? m_machines[b].Alike(a, -apart) : 0);
    };
    int most = 0;
    for (int apart = -WINDOW; apart <= WINDOW; apart++)
      most = std::max(most, alike(apart - 1) + alike(apart) + alike(apart + 1));
    return most;
  }

  // A machine starts a note. True if it follows another, which played this note
  // in the same place.
  bool Follow(unsigned machine, uint64_t note)
  {
    if (machine >= MACHINES)
      return false;
    Machine &m = m_machines[machine];
    while (!m.history.empty() && m_frame - m.history.front().first > MAX_LAG)
    {
      auto it = m.starts.find(m.history.front().second);
      it->second.pop_front();
      if (it->second.empty())
        m.starts.erase(it);
      m.history.pop_front();
    }
    m.history.push_back({ m_frame, note });
    m.starts[note].push_back(m_frame);

    for (unsigned o = 0; o < MACHINES; o++)
    {
      if (o == machine || m_machines[o].history.empty())
        continue;
      Machine::Other &other = m.others[o];
      other.alike.resize(MAX_LAG + 1);
      if (other.latest.size() >= LATEST)
      {
        for (uint16_t apart : other.latest.front())
          other.alike[apart]--;
        other.latest.pop_front();
      }
      std::vector<uint16_t> alike;
      const auto it = m_machines[o].starts.find(note);
      if (it != m_machines[o].starts.end())
        for (int64_t start : it->second)
          if (m_frame - start <= MAX_LAG && (alike.empty() || alike.back() != uint16_t(m_frame - start)))
            alike.push_back(uint16_t(m_frame - start));
      for (uint16_t apart : alike)
        other.alike[apart]++;
      other.latest.push_back(std::move(alike));
    }

    // Its leader must still play. One that follows this machine isn't one.
    const int lately = NotesLately(m);
    auto leads = [&](unsigned o)
    {
      int next = int(o);
      for (unsigned i = 0; i < MACHINES && next >= 0; i++)
      {
        if (next == int(machine))
          return false;
        next = m_machines[next].leader;
      }
      return NotesLately(m_machines[o]) * 3 >= lately;
    };
    if (m.leader >= 0)
    {
      const int alike = m.AlikeAround(m.leader, m.lag);
      if (alike < FOLLOWS_STILL || alike < AlikeNear(machine, m.leader) || !leads(m.leader))
        m.leader = -1;
    }
    if (m.leader < 0)
    {
      int most = FOLLOWS - 1;
      for (unsigned o = 0; o < MACHINES; o++)
      {
        if (o == machine || m.others[o].latest.size() < LATEST || !leads(o))
          continue;
        const int nearby = AlikeNear(machine, o) + 2;
        if (nearby >= LATEST * 3 / 4)   // (they are in step, as they mostly are)
          continue;
        for (int lag = WINDOW + 1; lag < MAX_LAG; lag++)
        {
          const int alike = m.AlikeAround(o, lag);
          if (alike > most && alike > nearby)
          {
            most = alike;
            m.leader = int(o);
            m.lag = lag;
          }
        }
      }
    }
    if (m.leader < 0)
      return false;
    const auto it = m_machines[m.leader].starts.find(note);
    return it != m_machines[m.leader].starts.end() && std::any_of(it->second.begin(), it->second.end(),
      [&](int64_t start) { return std::abs(m_frame - start - m.lag) <= 1; });
  }

  struct Note
  {
    uint64_t sound = 0;
    int64_t  start = 0, end = 0;
    uint32_t pitches[WINDOW] = {};    // in the last frames
    uint32_t copies = 0;              // the machines with a copy of it
    unsigned machine = 0;
    int      level = 0;
    bool     heard = false;
    bool     ended = false;
  };

  static bool HadPitch(const Note &n, uint32_t pitch)
  {
    return std::find(std::begin(n.pitches), std::end(n.pitches), pitch) != std::end(n.pitches);
  }

  void End(Voice &v)
  {
    if (v.note < 0)
      return;
    Note &n = m_notes[v.note];
    n.ended = true;
    n.end = m_frame;
    v.note = -1;
  }

  std::mutex m_mutex;
  std::vector<Note> m_notes;
  Machine m_machines[MACHINES];
  int64_t m_frame = 0;
};

// One song for all machines, for a game where each cabinet chooses its own (in
// Harley-Davidson they start the race on different ones, and a player can change
// it): two songs at once are noise. The song that a machine started last is
// everyone's. The others start it in place of their own if they start one just
// then, or are given it (Join) a few frames later if they don't.
class CLinkedSong
{
public:
  // Between frames
  void NextFrame() { m_frame++; }

  void Reset() { m_song = -1; }

  // A machine starts a song: the one that it has to start
  uint8_t Start(unsigned machine, uint8_t song)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    const bool follows = m_song >= 0 && m_frame - m_start <= WINDOW && !(m_joined & (1u << machine));
    if (!follows)
    {
      m_song = song;
      m_start = m_frame;
      m_joined = 0;
    }
    m_joined |= 1u << machine;
    return uint8_t(m_song);
  }

  // The song that a machine has yet to start, -1 none. Between frames.
  int Join(unsigned machine)
  {
    if (m_song < 0 || m_frame - m_start < WINDOW || (m_joined & (1u << machine)))
      return -1;
    m_joined |= 1u << machine;
    return m_song;
  }

private:
  static constexpr int WINDOW = 4;    // frames (fewer than CLinkedVoices', which then hears the song once)

  std::mutex m_mutex;
  int64_t  m_frame = 0, m_start = 0;
  int      m_song = -1;
  uint32_t m_joined = 0;              // the machines that have started it
};

// The level of several machines' sound in one output. What they share is heard
// once and their engines and effects add up, so it only comes down a little,
// and more for a frame that would clip.
class CLinkedMix
{
public:
  static float Gain(size_t machines) { return std::pow(float(machines), -0.25f); }

  // A frame of 16-bit samples
  void Limit(float *const *channels, int numChannels, int numSamples)
  {
    float peak = 0;
    for (int c = 0; c < numChannels; c++)
      for (int i = 0; i < numSamples; i++)
        peak = std::max(peak, std::fabs(channels[c][i]));
    const float fits = peak > 32000.0f ? 32000.0f / peak : 1.0f;
    const float target = fits < m_gain ? fits : m_gain + (fits - m_gain) * 0.03f;   // (up again in about a second)
    if (m_gain < 1.0f || target < 1.0f)
      for (int c = 0; c < numChannels; c++)
        for (int i = 0; i < numSamples; i++)
          channels[c][i] *= std::min(m_gain + (target - m_gain) * std::min(1.0f, float(i + 1) / 64.0f), 1.0f);
    m_gain = target > 0.999f ? 1.0f : target;
  }

private:
  float m_gain = 1.0f;
};

#endif  // INCLUDED_LINKEDVOICES_H
