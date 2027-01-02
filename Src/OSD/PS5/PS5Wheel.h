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
    uint32_t buttons;   // bit n: Supermodel's joystick button n (IsJoyButPressed: 0 A, 4 L1, 7 Start, 8 L3, 9 R3)
    bool up, down, left, right;   // the D-pad
    bool enter;                   // the press of the red dial (Enter): a coin
    bool plus, minus;             // + and -, beside the dial
  };
  bool Get(State *state);

  // Force feedback on the wheel's motor, from the game's drive board (any
  // thread): the pull (-1 to 1, as Supermodel's FFConstantForce), the
  // centring spring and the vibration (0 to 1). Sent straight to the wheel
  // over USB (PS5WheelUsb.h). Supermodel.ini: WheelForce, 0 (off) to 100
  // (60 by default), and WheelForceInvert = 1 if the wheel pulls the wrong
  // way. SetPaused: no force while the game is paused or in the menu.
  void ForceStop();
  void ForceConstant(float force);
  void ForceSpring(float strength);
  void ForceVibrate(float strength);
  void SetPaused(bool paused);

  // The red dial's clicks since the last call (+ clockwise), and the force's
  // strength (WheelForce, 0 to 100): set, and saved to Supermodel.ini when
  // save is true. A new strength shows on the RPM lights for 2 s.
  int TakeDialSteps();
  int ForceStrength();
  void SetForceStrength(int pct, bool save);
}
