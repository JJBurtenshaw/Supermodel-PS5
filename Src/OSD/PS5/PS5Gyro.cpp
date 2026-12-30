/*
 * Supermodel PS5 port (Vulkan): light gun aiming with the motion sensor
 * (PS5Gyro.h). The aim follows StubStation-PS5's src/controls.c
 * (aim_from_motion), by JJBurtenshaw, GPL-3.0-or-later.
 */
#include "OSD/PS5/PS5Gyro.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include <SDL.h>

#include "Game.h"
#include "Inputs/Inputs.h"
#include "OSD/PS5/PS5IniEdit.h"

extern "C"
{
  int sceUserServiceGetLoginUserIdList(int ids[4]);
  int scePadGetHandle(int user_id, int type, int index);
  int scePadReadState(int handle, void *data);
  int scePadSetMotionSensorState(int handle, bool enable);
  int scePadSetVibration(int handle, const void *param);   // ScePadVibrationParam: large motor, small motor (0-255)
}

namespace
{
  // scePad's state (layout as in Sony's pad.h; the read gets room to spare)
  struct PadData
  {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
    uint16_t padding;
    float quat[4];   // x, y, z, w
    float vel[3];
    float acc[3];
  };
  union PadBuffer
  {
    PadData d;
    uint8_t raw[512];
  };
  constexpr uint32_t ButtonL3 = 0x0002;
  constexpr int DataConnected = 0x4c;   // (as PS5Wheel.cpp and SDL read it)

  struct Aim
  {
    int handle = -1;
    bool motionSet = false, centred = false, r1 = false;
    uint32_t triedAt = 0;   // the last time a handle was looked for (SDL ticks)
    float last[4] = {};     // the last reading, and since when it hasn't changed
    uint32_t sameSince = 0;
    bool staleLogged = false;
    float centre[4] = {};
    float x = 0, y = 0;
  };
  int s_order[4] = { 0, 1, 2, 3 };   // each player's signed-in user, by the order they are signed in
  Aim s_aim[4];      // (the light guns are the first two; all four for vibration)
  int s_mode = -1;   // -1: not read yet, 0: the stick, 1: motion
  uint64_t s_last = 0;

  void QuatMul(const float a[4], const float b[4], float out[4])
  {
    out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  }

  // Where the controller points, from the centre: -1 to 1 across the screen
  // (y down). The sensor's axes are x right, y up, z towards the player.
  void AimFromMotion(const float centre[4], const float q[4], float *ax, float *ay)
  {
    float inv[4] = { -centre[0], -centre[1], -centre[2], centre[3] }, r[4];
    QuatMul(inv, q, r);
    float x = r[0], y = r[1], z = r[2], w = r[3];
    float vx = -(2.0f * (x * z + w * y));
    float vy = -(2.0f * (y * z - w * x));
    float vz = -(1.0f - 2.0f * (x * x + y * y));
    float yaw = atan2f(vx, -vz);
    float pitch = asinf(vy < -1.0f ? -1.0f : vy > 1.0f ? 1.0f : vy);
    const float yawRange = 0.42f, pitchRange = 0.26f;   // about 24 and 15 degrees to the edges
    *ax = yaw / yawRange;
    *ay = -pitch / pitchRange;
  }

  // The signed-in users, in order; returns how many
  int Users(int users[4])
  {
    int ids[4] = { -1, -1, -1, -1 }, n = 0;
    if (sceUserServiceGetLoginUserIdList(ids) == 0)
      for (int id : ids)
        if (id != -1)
          users[n++] = id;
    return n;
  }

  int Handle(int player)
  {
    Aim &a = s_aim[player];
    // looked for again every 2 s while there is none: a pad that isn't
    // signed in yet, or the system not ready when the first game starts
    const uint32_t now = SDL_GetTicks();
    if (a.handle < 0 && (!a.triedAt || now - a.triedAt >= 2000))
    {
      const bool first = !a.triedAt;
      a.triedAt = now ? now : 1;
      int users[4];
      const int n = Users(users), user = s_order[player];
      if (user < n)
      {
        a.handle = scePadGetHandle(users[user], 0, 0);
        if (a.handle >= 0 || first)
          printf("[ps5-gyro] player %d: pad handle %d (user %d of %d)\n", player + 1, a.handle, user + 1, n);
      }
      else if (first)
        printf("[ps5-gyro] player %d: no signed-in user for it (%d signed in)\n", player + 1, n);
    }
    return a.handle;
  }

  // The aim of one player from the motion sensor, false without one
  bool Read(int player, float dt, float *x, float *y)
  {
    Aim &a = s_aim[player];
    int h = Handle(player);
    if (h < 0)
      return false;
    if (!a.motionSet)
    {
      int err = scePadSetMotionSensorState(h, true);
      printf("[ps5-gyro] player %d: motion sensor %s (0x%08x)\n", player + 1, err ? "failed" : "on", (unsigned)err);
      a.motionSet = true;
    }
    PadBuffer b;
    memset(&b, 0, sizeof(b));
    const int err = scePadReadState(h, &b);
    if (err != 0)
    {
      if (!a.staleLogged)
        printf("[ps5-gyro] player %d: reading the pad failed (0x%08x)\n", player + 1, (unsigned)err);
      a.staleLogged = true;
      a.handle = -1;   // looked for again
      a.motionSet = false;
      return false;
    }
    const float *q = b.d.quat;
    // a sensor whose reading stays the same 2 s (turned off by someone else,
    // or never on): turned on again, once a second
    const uint32_t now = SDL_GetTicks();
    if (memcmp(q, a.last, sizeof(a.last)) != 0)
    {
      memcpy(a.last, q, sizeof(a.last));
      a.sameSince = now;
      a.staleLogged = false;
    }
    else if (now - a.sameSince >= 2000)
    {
      if (!a.staleLogged)
        printf("[ps5-gyro] player %d: the motion sensor's reading isn't changing: turned on again\n", player + 1);
      a.staleLogged = true;
      scePadSetMotionSensorState(h, true);
      a.sameSince = now - 1000;
    }
    if (!q[0] && !q[1] && !q[2] && !q[3])
      return false;
    bool r1 = (b.d.buttons & ButtonL3) != 0;   // L3 centres the aim
    if (!a.centred || (r1 && !a.r1))
    {
      memcpy(a.centre, q, sizeof(a.centre));
      a.centred = true;
      a.x = a.y = 0;
    }
    a.r1 = r1;
    float tx, ty;
    AimFromMotion(a.centre, q, &tx, &ty);
    float k = dt * 40.0f;   // a little smoothing against the sensor's jitter
    if (k > 1.0f)
      k = 1.0f;
    a.x += (tx - a.x) * k;
    a.y += (ty - a.y) * k;
    *x = a.x;
    *y = a.y;
    return true;
  }

  float Clamp1(float v)
  {
    return v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v;
  }

  // The time since the last frame's aim, in seconds; after a pause or a new
  // game (over 1 s), 0, and the aim centred again where the controllers point
  float FrameTime()
  {
    uint64_t now = SDL_GetPerformanceCounter();
    float dt = s_last ? float(double(now - s_last) / double(SDL_GetPerformanceFrequency())) : 0.0f;
    s_last = now;
    if (dt > 1.0f)
    {
      for (Aim &a : s_aim)
        a.centred = false;
      dt = 0.0f;
    }
    return dt;
  }
}

bool PS5Gyro::Motion(const std::string &iniPath)
{
  if (s_mode < 0)
    s_mode = PS5Ini::GetGlobal(iniPath, "GunAim") == "stick" ? 0 : 1;
  return s_mode == 1;
}

void PS5Gyro::SetMotion(bool on)
{
  s_mode = on ? 1 : 0;
  for (Aim &a : s_aim)
    a.centred = false;
}

void PS5Gyro::Apply(CInputs *inputs, uint32_t gameInputs, const std::string &iniPath, bool turret)
{
  const uint32_t guns = Game::INPUT_GUN1 | Game::INPUT_GUN2 | Game::INPUT_ANALOG_GUN1 | Game::INPUT_ANALOG_GUN2;
  if (!inputs || !((gameInputs & guns) || turret) || !Motion(iniPath))
    return;
  const float dt = FrameTime();
  // Desert Tank: the gun's height (the yoke pushed and pulled, the analog
  // joystick's Y: 0 raises it) from where player 1's controller points
  if (turret && inputs->analogJoyY)
  {
    float x, y;
    if (Read(0, dt, &x, &y))
      inputs->analogJoyY->value = (UINT16)lroundf(127.5f + Clamp1(y) * 127.5f);
    return;
  }
  for (int i = 0; i < 2; i++)
  {
    const uint32_t gun = i ? Game::INPUT_GUN2 : Game::INPUT_GUN1;
    const uint32_t analog = i ? Game::INPUT_ANALOG_GUN2 : Game::INPUT_ANALOG_GUN1;
    if (!(gameInputs & (gun | analog)))
      continue;
    float x, y;
    if (!Read(i, dt, &x, &y))
      continue;   // no motion sensor: the stick, as mapped
    bool off = fabsf(x) > 1.05f || fabsf(y) > 1.05f;
    x = Clamp1(x);
    y = Clamp1(y);
    if (gameInputs & gun)
    {
      inputs->gunX[i]->value = (UINT16)lroundf(400.5f + x * 250.5f);   // 150 to 651
      inputs->gunY[i]->value = (UINT16)lroundf(272.5f + y * 192.5f);   // 80 (top) to 465
      if (off)   // pointed away from the screen: reloads, as a real gun
        inputs->trigger[i]->offscreenValue = 1;
    }
    else
    {
      inputs->analogGunX[i]->value = (UINT16)lroundf(127.5f + x * 127.5f);   // 0 to 255
      inputs->analogGunY[i]->value = (UINT16)lroundf(127.5f - y * 127.5f);   // 255 at the top
    }
  }
}

bool PS5Gyro::MotionStick(const std::string &name, const std::string &parent)
{
  return name == "swtrilgy" || parent == "swtrilgy";
}

void PS5Gyro::ApplyStick(CInputs *inputs, const std::string &iniPath)
{
  if (!inputs || !inputs->analogJoyX || !inputs->analogJoyY || !Motion(iniPath))
    return;
  const float dt = FrameTime();
  float x, y;
  if (!Read(0, dt, &x, &y))
    return;   // no motion sensor: the stick, as mapped
  // the left stick pushed (a quarter of the way or more): the stick, as polled
  auto pushed = [](const std::shared_ptr<CAxisInput> &a) { return abs(int(a->value) - 0x80) >= 0x20; };
  if (pushed(inputs->analogJoyX) || pushed(inputs->analogJoyY))
    return;
  // a little dead zone in the middle, so that a controller held still flies straight
  auto dead = [](float v) {
    const float d = 0.05f;
    v = Clamp1(v);
    return fabsf(v) <= d ? 0.0f : (v - (v > 0 ? d : -d)) / (1.0f - d);
  };
  x = dead(x);
  y = dead(y);
  // pointed up is the stick pushed up (its Y axis negative, low values),
  // unless up and down are turned over (_INV in the stick's mapping)
  const char *my = inputs->analogJoyY->GetMapping();
  if (my && strstr(my, "_INV"))
    y = -y;
  const char *mx = inputs->analogJoyX->GetMapping();
  if (mx && strstr(mx, "_INV"))
    x = -x;
  inputs->analogJoyX->value = (UINT16)lroundf(127.5f + x * 127.5f);   // 0 (left) to 255
  inputs->analogJoyY->value = (UINT16)lroundf(127.5f + y * 127.5f);   // 0 (up) to 255
}

namespace
{
  // per pad: the motor strengths wanted (0-255 each, large << 8 | small),
  // and the last sent (-1: none yet)
  std::atomic<int> s_rumbleWant[4] = { {0}, {0}, {0}, {0} };
  int s_rumbleSent[4] = { -1, -1, -1, -1 };
}

int PS5Gyro::RefreshPads(bool connectedFirst, std::vector<int> *devices)
{
  int users[4], on[4], off[4], nOn = 0, nOff = 0;
  const int n = Users(users);
  for (int i = 0; i < n; i++)
  {
    PadBuffer b;
    memset(&b, 0, sizeof(b));
    const int h = scePadGetHandle(users[i], 0, 0);
    int err = h < 0 ? h : scePadReadState(h, &b);
    // (one opened just now may take a moment to report)
    for (int tries = 0; tries < 10 && err == 0 && !b.raw[DataConnected]; tries++)
    {
      SDL_Delay(10);
      err = scePadReadState(h, &b);
    }
    const bool connected = err == 0 && b.raw[DataConnected];
    printf("[ps5-pad] signed-in user %d: controller %s (0x%08x)\n", i + 1, connected ? "on" : "off", (unsigned)err);
    if (connected)
      on[nOn++] = i;
    else
      off[nOff++] = i;
  }
  for (int i = 0; i < 4; i++)
    s_order[i] = !connectedFirst || i >= n ? i : i < nOn ? on[i] : off[i - nOn];
  for (Aim &a : s_aim)
    a = Aim();   // the handles looked up again, for the new order
  devices->assign(s_order, s_order + n);
  return nOn;
}

int PS5Gyro::PlayerOf(int device)
{
  for (int i = 0; i < 4; i++)
    if (s_order[i] == device)
      return i;
  return 0;
}

void PS5Gyro::Rumble(int pad, float large, float small)
{
  if (pad < 0 || pad >= 4)
    return;
  auto level = [](float v) { return v <= 0.0f ? 0 : v >= 1.0f ? 255 : (int)lroundf(v * 255.0f); };
  s_rumbleWant[pad] = level(large) << 8 | level(small);
}

void PS5Gyro::FlushRumble(bool stop)
{
  if (stop)   // (the game over or paused: what it wanted is not taken up again unless it sends it again)
    for (auto &w : s_rumbleWant)
      w = 0;
  for (int pad = 0; pad < 4; pad++)
  {
    if (stop && s_rumbleSent[pad] < 0)
      continue;   // never on
    const int want = stop ? 0 : s_rumbleWant[pad].load();
    if (want == s_rumbleSent[pad])
      continue;
    if (want == 0 && s_rumbleSent[pad] < 0)
    {
      s_rumbleSent[pad] = 0;   // never on: nothing to turn off
      continue;
    }
    int h = Handle(pad);
    if (h < 0)
      continue;
    uint8_t param[2] = { uint8_t(want >> 8), uint8_t(want) };
    int err = scePadSetVibration(h, param);
    if (s_rumbleSent[pad] < 0 || err)
      printf("[ps5-rumble] pad %d: %d/%d (0x%08x)\n", pad + 1, param[0], param[1], (unsigned)err);
    s_rumbleSent[pad] = want;
  }
}
