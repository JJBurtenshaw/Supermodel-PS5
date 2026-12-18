/*
 * Supermodel PS5 port (Vulkan): a Logitech G29 racing wheel (switch on PS4)
 * as player 1's controller, read through libScePad's special port (type 2,
 * device class 6) with scePadDeviceClassParseData.
 *
 * How the console reports the wheel (the special port, the device class,
 * the parsed data's offsets, the buttons in the DualSense's bit positions)
 * comes from Shadow1363's WheelSupport (G29-ALL-GAMES-PLAN.md and
 * payload/wheelprobe_pad.c, https://github.com/Shadow1363/WheelSupport,
 * GPL-3.0-or-later), which took them from thenayr's VIVR
 * (https://github.com/thenayr/vivr, GPL-3.0).
 */
#pragma once

#include <cstdint>
#include <string>

namespace PS5Wheel
{
  // Makes the thread that reads the wheel (once; later calls do nothing). It
  // waits, doing nothing, until SetActive(true). Supermodel.ini's [ Global ]
  // section: Wheel = 0 turns it off; WheelRange is the steering's lock to
  // lock in degrees (270 by default).
  void Start(const std::string &iniPath);

  // true while a game driven with a wheel or handlebars runs: the wheel is
  // looked for (every 5 s until one is found) and read; false: it is let go
  // of, and nothing more is done until the next such game.
  void SetActive(bool active);

  // The wheel's latest state, as SDL's game controller gives a pad's: false
  // while no wheel is connected, or the game doesn't use one.
  struct State
  {
    int steer;          // -32768 (full left) to 32767
    int gas, brake;     // 0 to 32767
    uint32_t buttons;   // bit n: SDL game controller button n (A = Cross, ...)
    bool up, down, left, right;   // the D-pad
  };
  bool Get(State *state);
}
