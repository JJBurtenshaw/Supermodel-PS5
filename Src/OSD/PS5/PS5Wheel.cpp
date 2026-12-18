/*
 * Supermodel PS5 port (Vulkan): a Logitech G29 as player 1's controller
 * (PS5Wheel.h). What libScePad reports for the wheel was found by
 * Shadow1363's WheelSupport (https://github.com/Shadow1363/WheelSupport)
 * and thenayr's VIVR (https://github.com/thenayr/vivr), both GPL-3.0.
 */
#include "OSD/PS5/PS5Wheel.h"

#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#include "OSD/PS5/PS5IniEdit.h"

extern "C"
{
  int sceUserServiceGetLoginUserIdList(int ids[4]);
  int scePadOpen(int user_id, int type, int index, const void *param);
  int scePadGetHandle(int user_id, int type, int index);
  int scePadClose(int handle);
  int scePadReadState(int handle, void *data);
  int scePadGetControllerInformation(int handle, void *info);
  int scePadDeviceClassParseData(int handle, const void *data, void *out);
}

namespace
{
  constexpr int PadTypeSpecial = 2;              // the special port: wheels, sticks
  constexpr int ClassWheel = 6;                  // scePadGetControllerInformation's device class
  constexpr unsigned ErrAlreadyOpen = 0x80920004u;

  // ScePadData: the buttons first, connected at 0x4c
  constexpr int DataConnected = 0x4c;
  // ScePadDeviceClassData for a wheel: valid at 0x04, the angle in degrees
  // (left negative) at 0x08, the pedals as u16 (0 at rest, 65535 floored)
  constexpr int ParsedValid = 0x04, ParsedAngle = 0x08, ParsedGas = 0x0e, ParsedBrake = 0x10;

  // the wheel's buttons, in the DualSense's bit positions, and the SDL game
  // controller button each one is
  struct ButtonMap
  {
    uint32_t bit;
    int sdl;
  };
  const ButtonMap s_buttons[] = {
    { 0x4000, 0 },    // Cross: A
    { 0x2000, 1 },    // Circle: B
    { 0x8000, 2 },    // Square: X
    { 0x1000, 3 },    // Triangle: Y
    { 0x0400, 4 },    // left paddle (L1)
    { 0x0800, 5 },    // right paddle (R1)
    { 0x0008, 7 },    // Options: Start
    { 0x0002, 8 },    // L3
    { 0x0004, 9 },    // R3
  };
  constexpr uint32_t BitL2 = 0x0100, BitR2 = 0x0200;
  constexpr uint32_t BitUp = 0x0010, BitRight = 0x0020, BitDown = 0x0040, BitLeft = 0x0080;

  std::mutex s_lock;
  std::condition_variable s_wake;   // SetActive's changes
  bool s_started = false;
  bool s_active = false;            // a game that uses the wheel is running
  bool s_connected = false;
  PS5Wheel::State s_state;

  float s_range = 270.0f;   // lock to lock, in degrees

  int Clamp(int v, int lo, int hi)
  {
    return v < lo ? lo : v > hi ? hi : v;
  }

  void Publish(bool connected, const PS5Wheel::State &state)
  {
    std::lock_guard<std::mutex> guard(s_lock);
    s_connected = connected;
    s_state = state;
  }

  // The wheel's handle on the special port of a signed-in user, -1 without one
  int Open(bool log)
  {
    int ids[4] = { -1, -1, -1, -1 };
    if (sceUserServiceGetLoginUserIdList(ids) != 0)
      return -1;
    for (int id : ids)
    {
      if (id == -1)
        continue;
      bool ours = true;
      int h = scePadOpen(id, PadTypeSpecial, 0, nullptr);
      if ((unsigned)h == ErrAlreadyOpen)
      {
        h = scePadGetHandle(id, PadTypeSpecial, 0);
        ours = false;
      }
      if (h < 0)
      {
        if (log)
          printf("[ps5-wheel] user %#x: no special port (0x%08x)\n", (unsigned)id, (unsigned)h);
        continue;
      }
      uint8_t info[0x100];
      memset(info, 0, sizeof(info));
      const int err = scePadGetControllerInformation(h, info);
      int cls = -1;
      memcpy(&cls, info + 0x10, sizeof(cls));
      if (err == 0 && cls == ClassWheel)
      {
        printf("[ps5-wheel] user %#x: steering wheel on handle %d, %.0f degrees lock to lock\n", (unsigned)id, h,
               s_range);
        return h;
      }
      if (log)
        printf("[ps5-wheel] user %#x: special port %d is device class %d (0x%08x), not a wheel\n", (unsigned)id, h,
               cls, (unsigned)err);
      if (ours)
        scePadClose(h);
    }
    return -1;
  }

  // Pedals read 65535 until the wheel's first report: 0 until one is seen
  // below that
  struct Pedal
  {
    bool live = false;
    int Value(uint16_t raw)
    {
      if (raw < 0xff00)
        live = true;
      return live ? (int)raw >> 1 : 0;
    }
  };

  // Waits until a game uses the wheel (or for the time given, when one
  // does): false while none does
  bool WaitActive(std::chrono::milliseconds wait)
  {
    std::unique_lock<std::mutex> lock(s_lock);
    s_wake.wait(lock, [] { return s_active; });
    s_wake.wait_for(lock, wait, [] { return !s_active; });
    return s_active;
  }

  bool Active()
  {
    std::lock_guard<std::mutex> guard(s_lock);
    return s_active;
  }

  void Run()
  {
    bool logged = false;
    for (;;)
    {
      WaitActive(std::chrono::milliseconds(0));   // nothing done until a wheel game starts
      // looked for every 5 s, while such a game runs and there is none
      int h = Open(!logged);
      logged = true;
      if (h < 0)
      {
        WaitActive(std::chrono::seconds(5));
        continue;
      }
      Pedal gas, brake;
      bool wasConnected = false;
      for (;;)
      {
        alignas(16) uint8_t data[0x400];
        alignas(16) uint8_t parsed[0x40];
        memset(data, 0, sizeof(data));
        memset(parsed, 0, sizeof(parsed));
        if (!Active())
        {
          printf("[ps5-wheel] the game doesn't use the wheel: let go of\n");
          break;
        }
        const int err = scePadReadState(h, data);
        if (err != 0)
        {
          printf("[ps5-wheel] reading the wheel failed (0x%08x): looked for again\n", (unsigned)err);
          break;
        }
        const bool connected = data[DataConnected] && scePadDeviceClassParseData(h, data, parsed) == 0 &&
                               parsed[ParsedValid];
        if (connected != wasConnected)
          printf("[ps5-wheel] wheel %s\n", connected ? "connected" : "disconnected");
        wasConnected = connected;
        PS5Wheel::State st = {};
        if (connected)
        {
          float angle;
          uint16_t g, b;
          uint32_t buttons;
          memcpy(&angle, parsed + ParsedAngle, sizeof(angle));
          memcpy(&g, parsed + ParsedGas, sizeof(g));
          memcpy(&b, parsed + ParsedBrake, sizeof(b));
          memcpy(&buttons, data, sizeof(buttons));
          buttons &= 0x7fffffffu;   // set by libScePad after the PS button
          if (!std::isfinite(angle))
            angle = 0.0f;
          st.steer = Clamp((int)lroundf(angle / (s_range * 0.5f) * 32767.0f), -32768, 32767);
          st.gas = gas.Value(g);
          st.brake = brake.Value(b);
          if (buttons & BitR2)   // the wheel's own R2 and L2: gas and brake floored
            st.gas = 32767;
          if (buttons & BitL2)
            st.brake = 32767;
          for (const ButtonMap &m : s_buttons)
            if (buttons & m.bit)
              st.buttons |= 1u << m.sdl;
          st.up = buttons & BitUp;
          st.down = buttons & BitDown;
          st.left = buttons & BitLeft;
          st.right = buttons & BitRight;
        }
        else
          gas.live = brake.live = false;   // reconnected: the pedals read 65535 again until a report
        Publish(connected, st);
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
      }
      Publish(false, PS5Wheel::State {});
      scePadClose(h);
      WaitActive(std::chrono::seconds(2));
    }
  }
}

void PS5Wheel::Start(const std::string &iniPath)
{
  if (s_started)
    return;
  s_started = true;
  if (PS5Ini::GetGlobal(iniPath, "Wheel") == "0")
  {
    printf("[ps5-wheel] off (Wheel = 0)\n");
    return;
  }
  const std::string range = PS5Ini::GetGlobal(iniPath, "WheelRange");
  if (!range.empty())
  {
    const int r = atoi(range.c_str());
    if (r >= 40 && r <= 900)
      s_range = (float)r;
  }
  // its own thread: a libScePad call that hangs (as one can on the special
  // port) holds up only the wheel, not the game
  std::thread(Run).detach();
}

void PS5Wheel::SetActive(bool active)
{
  {
    std::lock_guard<std::mutex> guard(s_lock);
    s_active = active;
  }
  s_wake.notify_all();
}

bool PS5Wheel::Get(State *state)
{
  std::lock_guard<std::mutex> guard(s_lock);
  if (!s_active || !s_connected)
    return false;
  *state = s_state;
  return true;
}
