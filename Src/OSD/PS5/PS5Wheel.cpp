/*
 * Supermodel PS5 port (Vulkan): a Logitech G29 as player 1's controller
 * (PS5Wheel.h). What libScePad reports for the wheel was found by
 * Shadow1363's WheelSupport (https://github.com/Shadow1363/WheelSupport)
 * and thenayr's VIVR (https://github.com/thenayr/vivr), both GPL-3.0.
 */
#include "OSD/PS5/PS5Wheel.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#include "OSD/PS5/PS5IniEdit.h"
#include "OSD/PS5/PS5WheelUsb.h"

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
  // the red dial, + and -, as in the wheel's USB report (WheelSupport's
  // g29_layout.h, byte 54): Enter (the dial pressed) 0x01; where VIVR's
  // notes put them in ScePadData
  constexpr int DataDial = 0x77;
  constexpr uint8_t DialEnter = 0x01, DialMinus = 0x08, DialPlus = 0x10;
  constexpr uint8_t DialClockwise = 0x04, DialAnticlockwise = 0x02;   // a short pulse a click (as g29_layout.h has them; seen on the console)
  std::atomic<int> s_dialSteps { 0 };   // clicks not yet taken by TakeDialSteps: + clockwise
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

  // Force feedback: what the game's drive board asks for (any thread), and
  // the settings
  std::atomic<float> s_ffConstant { 0.0f };   // -1 to 1
  std::atomic<float> s_ffSpring { -1.0f };    // 0 to 1; -1: the game hasn't set one
  std::atomic<float> s_ffVibrate { 0.0f };    // 0 to 1
  std::atomic<bool> s_ffPaused { false };
  std::atomic<int> s_forcePct { 60 };   // WheelForce: 0 (off) to 100
  bool s_forceInvert = false;   // WheelForceInvert
  std::string s_iniPath;
  constexpr unsigned RestSpring = 20;   // the spring outside the game and while paused (VIVR's 20 %)

  int Clamp(int v, int lo, int hi)
  {
    return v < lo ? lo : v > hi ? hi : v;
  }

  uint64_t NowMs()
  {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  }

  // The wheel's motor, over USB (PS5WheelUsb.h), driven from the wheel's
  // thread: opened once the wheel is found, let go of with the wheel
  class Feedback
  {
  public:
    void Connected()
    {
      if (m_tried)
        return;
      m_tried = true;
      m_ok = PS5WheelUsb_Open() == 0;
      if (!m_ok)
      {
        printf("[ps5-wheel] force feedback: off (the wheel can't be written to)\n");
        return;
      }
      // the RPM lights for a second: the wheel takes what is sent
      const int r = PS5WheelUsb_Leds(5);
      printf("[ps5-wheel] force feedback: ready, %d %%%s; lights test %s (%d)\n", s_forcePct.load(),
             s_forceInvert ? ", inverted" : "", r ? "failed" : "sent", r);
      m_ledsOff = NowMs() + 1000;
      m_played = 0;
      m_spring = 1000;
    }

    void Update()
    {
      if (!m_ok)
        return;
      const uint64_t now = NowMs();
      if (m_ledsOff && now >= m_ledsOff)
      {
        Check(PS5WheelUsb_Leds(0), "lights");
        m_ledsOff = 0;
      }
      const int pct = s_forcePct.load();
      if (pct != m_shownPct)   // a new strength (the dial): on the RPM lights for 2 s, one a 20 %
      {
        if (m_shownPct >= 0)
        {
          Check(PS5WheelUsb_Leds((unsigned)(pct + 19) / 20), "lights");
          m_ledsOff = now + 2000;
        }
        m_shownPct = pct;
      }
      const bool paused = s_ffPaused.load();
      const float k = pct / 100.0f;
      // the spring, in 5 % steps (the wheel's own are coarser)
      const float game = s_ffSpring.load();
      unsigned spring = paused || game < 0.0f ? RestSpring : (unsigned)lroundf(game * k * 20.0f) * 5u;
      if (spring != m_spring)
      {
        if (Check(PS5WheelUsb_Spring(spring), "spring") && m_springLogs < 10)
        {
          printf("[ps5-wheel] force feedback: spring %u %%\n", spring);
          m_springLogs++;
        }
        m_spring = spring;
      }
      // the constant force (the game's pull on the wheel), and the vibration
      // as a force that flips side every 15 ms (VIVR's buzz)
      float force = paused ? 0.0f : -s_ffConstant.load();   // (as Supermodel's SDL force feedback: positive pulls left)
      const float vibrate = paused ? 0.0f : s_ffVibrate.load();
      if (vibrate > 0.02f)
      {
        if (now >= m_flipAt)
        {
          m_flipAt = now + 15;
          m_dir = -m_dir;
        }
        force += m_dir * vibrate * 0.5f;
      }
      if (s_forceInvert)
        force = -force;
      int level = Clamp((int)lroundf(force * k * 127.0f), -127, 127);
      if (level > -3 && level < 3)
        level = 0;
      if (level != m_played)
      {
        if (Check(PS5WheelUsb_Force(level), "force"))
          m_played = level;
        m_sends++;
      }
      if (now - m_statsAt >= 10000)
      {
        if (m_sends)
          printf("[ps5-wheel] force feedback: %u commands in 10 s, %u errors\n", m_sends, m_errors);
        m_statsAt = now;
        m_sends = 0;
      }
    }

    // the wheel let go of: no force, the resting spring, the lights off
    void Release()
    {
      if (m_ok)
      {
        PS5WheelUsb_Force(0);
        PS5WheelUsb_Spring(RestSpring);
        PS5WheelUsb_Leds(0);
        PS5WheelUsb_Close();
        printf("[ps5-wheel] force feedback: let go of (%u errors)\n", m_errors);
      }
      *this = Feedback();
    }

  private:
    // false on an error; after 20 in a row the motor is left alone
    bool Check(int r, const char *what)
    {
      if (r == 0)
      {
        m_inARow = 0;
        return true;
      }
      m_errors++;
      if (m_errors <= 5)
        printf("[ps5-wheel] force feedback: %s error %d\n", what, r);
      if (++m_inARow >= 20)
      {
        printf("[ps5-wheel] force feedback: 20 errors in a row, off until the next game\n");
        PS5WheelUsb_Close();
        m_ok = false;
      }
      return false;
    }

    bool m_tried = false, m_ok = false;
    int m_played = 0, m_dir = 1;
    unsigned m_spring = 1000, m_springLogs = 0;
    int m_shownPct = -1;
    unsigned m_errors = 0, m_inARow = 0, m_sends = 0;
    uint64_t m_flipAt = 0, m_ledsOff = 0, m_statsAt = 0;
  };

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
      Feedback feedback;
      bool wasConnected = false;
      uint8_t dialWas = 0;
      int dialLogs = 0;
      uint32_t buttonsWas = 0;
      int buttonLogs = 0;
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
          const uint8_t dial = data[DataDial];
          st.enter = dial & DialEnter;
          st.plus = dial & DialPlus;
          st.minus = dial & DialMinus;
          if (buttons != buttonsWas && buttonLogs < 40)   // (which bits each of the wheel's buttons is, on the console)
          {
            printf("[ps5-wheel] buttons %08x\n", (unsigned)buttons);
            buttonLogs++;
          }
          buttonsWas = buttons;
          if (dial != dialWas && dialLogs < 20)   // (to see the dial's bits on the console)
          {
            printf("[ps5-wheel] dial byte %02x\n", dial);
            dialLogs++;
          }
          if ((dial & DialClockwise) && !(dialWas & DialClockwise))
            s_dialSteps++;
          if ((dial & DialAnticlockwise) && !(dialWas & DialAnticlockwise))
            s_dialSteps--;
          dialWas = dial;
        }
        else
          gas.live = brake.live = false;   // reconnected: the pedals read 65535 again until a report
        Publish(connected, st);
        if (connected)
        {
          feedback.Connected();
          feedback.Update();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
      }
      Publish(false, PS5Wheel::State {});
      feedback.Release();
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
  const std::string force = PS5Ini::GetGlobal(iniPath, "WheelForce");
  if (!force.empty())
    s_forcePct = Clamp(atoi(force.c_str()), 0, 100);
  s_iniPath = iniPath;
  s_forceInvert = PS5Ini::GetGlobal(iniPath, "WheelForceInvert") == "1";
  // its own thread: a libScePad call that hangs (as one can on the special
  // port) holds up only the wheel, not the game
  std::thread(Run).detach();
}

void PS5Wheel::SetActive(bool active)
{
  // each game starts with no force and its own spring
  s_ffConstant = 0.0f;
  s_ffVibrate = 0.0f;
  s_ffSpring = -1.0f;
  s_ffPaused = false;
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

void PS5Wheel::ForceStop()
{
  s_ffConstant = 0.0f;
  s_ffVibrate = 0.0f;
}

void PS5Wheel::ForceConstant(float force)
{
  s_ffConstant = force < -1.0f ? -1.0f : force > 1.0f ? 1.0f : force;
}

void PS5Wheel::ForceSpring(float strength)
{
  s_ffSpring = strength < 0.0f ? 0.0f : strength > 1.0f ? 1.0f : strength;
}

void PS5Wheel::ForceVibrate(float strength)
{
  s_ffVibrate = strength < 0.0f ? 0.0f : strength > 1.0f ? 1.0f : strength;
}

void PS5Wheel::SetPaused(bool paused)
{
  s_ffPaused = paused;
}

int PS5Wheel::TakeDialSteps()
{
  return s_dialSteps.exchange(0);
}

int PS5Wheel::ForceStrength()
{
  return s_forcePct.load();
}

void PS5Wheel::SetForceStrength(int pct, bool save)
{
  s_forcePct = Clamp(pct, 0, 100);
  if (save && !s_iniPath.empty())
    PS5Ini::SetGlobal(s_iniPath, { { "WheelForce", std::to_string(s_forcePct.load()) } });
}
