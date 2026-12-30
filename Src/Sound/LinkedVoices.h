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
 * The boards may run on their own threads. NextFrame is called between frames.
 */

#ifndef INCLUDED_LINKEDVOICES_H
#define INCLUDED_LINKEDVOICES_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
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
    float gain = 1.0f;      // for chips that fade a voice in

    bool Heard() const { return twin < 0; }
    // The gain for one more sample
    float NextGain()
    {
      gain += ((twin < 0 ? 1.0f : 0.0f) - gain) * 0.005f;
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

    Note &n = m_notes[free];
    n = Note();
    n.sound = sound;
    n.machine = machine;
    n.start = m_frame;
    n.heard = v.twin < 0;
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
  int64_t m_frame = 0;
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
