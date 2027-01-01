/*
 * Supermodel PS5 port (Vulkan): aiming the light guns with the DualSense's
 * motion sensor, as StubStation-PS5 (JJBurtenshaw, GPL-3.0-or-later) aims
 * its gun (src/controls.c): the controller's orientation, from scePad,
 * relative to where it pointed when the aim was centred.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

class CInputs;

namespace PS5Gyro
{
  // Motion aiming (the default) or the left stick, saved as GunAim in
  // Supermodel.ini ("motion" or "stick")
  bool Motion(const std::string &iniPath);
  void SetMotion(bool on);

  // After the inputs are polled: points player 1's gun (and player 2's, with
  // a second controller) where each controller points, for the gun inputs
  // in gameInputs (Game::INPUT_GUN1 and the like). L3 centres the aim.
  // turret: Desert Tank, whose gun's height (the analog joystick's Y) follows
  // where player 1's controller points up and down.
  void Apply(CInputs *inputs, uint32_t gameInputs, const std::string &iniPath, bool turret = false);

  // The games whose flight stick follows the controller's motion as the guns
  // do (Star Wars Trilogy): by the game's name or its parent's
  bool MotionStick(const std::string &name, const std::string &parent);

  // After the inputs are polled, in those games: player 1's analog joystick
  // (X and Y) where the controller points, for Aim with set to motion. The
  // left stick still works: pushed, it takes over until it is let go. Up and
  // down follow the stick's mapping, turned over with it (Invert up/down).
  // L3 centres, as for the guns.
  void ApplyStick(CInputs *inputs, const std::string &iniPath);

  // Force feedback on the DualSense's motors: the strengths (0 to 1) wanted
  // for a pad (0 player 1), set from any thread (the drive board's), and
  // sent to the pads by FlushRumble on the main thread, after Apply; stop:
  // both motors off (the game paused, in the menu, or over)
  void Rumble(int pad, float large, float small);
  void FlushRumble(bool stop);

  // The adaptive triggers of every player's controller (Settings > Controls >
  // Trigger effects, as StubStation-PS5's), called each frame on the main
  // thread: 0 off, 1 automatic (a brake and a gas pedal in the driving games,
  // a gun's trigger in the light gun games, by gameInputs), then one feel for
  // every game: 2 click, 3 light click, 4 firm, 5 buzz.
  void Triggers(int feel, uint32_t gameInputs);

  // Who plays with which controller, looked up as a game starts. SDL has a
  // game controller for each signed-in user, in the order they are signed in,
  // whether or not it is switched on. connectedFirst: the ones switched on
  // become the first players'. devices gets the SDL device number of each
  // player's controller. Returns how many are switched on.
  int RefreshPads(bool connectedFirst, std::vector<int> *devices);

  // How many are switched on now. Who plays with which doesn't change.
  int ConnectedPads();

  // The player (0 to 3) whose controller has this SDL device number
  int PlayerOf(int device);
}
