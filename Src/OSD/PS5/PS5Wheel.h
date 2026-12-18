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
  // Starts looking for the wheel, on a thread of its own (once; later calls
  // do nothing). Supermodel.ini's [ Global ] section: Wheel = 0 turns it off;
  // WheelRange is the steering's lock to lock in degrees (270 by default).
  void Start(const std::string &iniPath);

  // The wheel's latest state, as SDL's game controller gives a pad's: false
  // while no wheel is connected.
  struct State
  {
    int steer;          // -32768 (full left) to 32767
    int gas, brake;     // 0 to 32767
    uint32_t buttons;   // bit n: SDL game controller button n (A = Cross, ...)
    bool up, down, left, right;   // the D-pad
  };
  bool Get(State *state);
}
