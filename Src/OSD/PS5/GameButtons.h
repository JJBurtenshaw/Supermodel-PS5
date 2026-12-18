#ifndef INCLUDED_PS5_GAMEBUTTONS_H
#define INCLUDED_PS5_GAMEBUTTONS_H

// Each game's own names for its buttons, for the in-game menu's Buttons
// screen. Supermodel shares one set of inputs between the games of an input
// type ("fighting": Punch, Kick, Guard, Escape), but the boards read those
// bits as each cabinet wired them: Dynamite Cop's third button is Jump, Dead or
// Alive's are Hold, Punch, Kick, and most games have no fourth. The names come
// from MAME's input ports (sega/model1.cpp, model2.cpp, segas32.cpp) and from
// what this port's drivers read (Model1.cpp, Model2.cpp, System32.cpp). Where
// MAME has no name for a button, it is "Button n".
//
// Name(): nullptr to keep the input's own name, "" for an input the game
// doesn't read (left off the screen), or the cabinet's name.

#include <cstring>
#include <string>

namespace PS5GameButtons
{
  struct Entry
  {
    const char *games;    // the sets, separated by spaces (clones listed too)
    const char *buttons;  // "Id=Name;Id=Name": an empty name, a button the game doesn't read
  };

  static const Entry kEntries[] =
  {
    // ---- Model 1
    { "vf", "Escape=" },
    { "wingwar wingwaru wingwarj wingwar360", "AnalogJoyTrigger=Machine Gun;AnalogJoyTrigger2=Missile;AnalogJoyEvent=Smoke;AnalogJoyEvent2=" },
    { "netmerc", "AnalogJoyTrigger=Trigger;AnalogJoyTrigger2=Thumb Button;AnalogJoyEvent=Headset Switch;AnalogJoyEvent2=" },
    { "swa swaj", "AnalogJoyTrigger=Button 1;AnalogJoyTrigger2=Button 2;AnalogJoyEvent=Button 3;AnalogJoyEvent2=" },

    // ---- Model 2: MAME's model2crx port set, 4 bits a player (Punch, Kick, Guard, Escape here)
    { "vf2 vf2b vf2a vf2o fvipers fvipersb fvipersa lastbrnx lastbrnxu lastbrnxj", "Escape=" },
    { "doa doaa doaab doaae doab", "Punch=Hold;Kick=Punch;Guard=Kick;Escape=" },
    { "schamp sfight", "Guard=Barrier;Escape=" },
    { "dynamcop dyndeka2 dynamcopb dyndeka2b dynamcopc", "Guard=Jump;Escape=" },
    { "zerogun zeroguna zerogunaj zerogunj pltkids pltkidsa", "Punch=Shot;Kick=Bomb;Guard=;Escape=" },
    { "dynabb dynabb97", "Punch=Pitch / Throw;Kick=Advance Runners;Guard=Bat Swing;Escape=" },
    { "hpyagu98", "Punch=Swing / Pitch / Throw;Kick=Advance Runners;Guard=Retreat Runners;Escape=" },
    { "airwlkrs", "Punch=Button 1;Kick=Button 2;Guard=Button 3;Escape=" },
    { "rascot2", "Punch=Button 1;Kick=Button 2;Guard=Button 3;Escape=Button 4" },
    { "motoraid motoraiddx", "Guard=;Escape=;GearShiftUp=;GearShiftDown=" },
    { "powsled powsledr powsledm", "Punch=Entry;Kick=Call;Guard=;Escape=Cancel Error;GearShiftUp=;GearShiftDown=" },
    { "segawski", "Punch=Pitch Left;Kick=Pitch Right;Guard=Set;Escape=;AnalogJoyTrigger=;AnalogJoyTrigger2=;AnalogJoyEvent=;AnalogJoyEvent2=" },
    { "topskatr topskatru topskatruo topskatrj", "Punch=Jump Front;Kick=Jump Tail;Guard=;Escape=;AnalogJoyTrigger=;AnalogJoyTrigger2=;"
                "AnalogJoyEvent=;AnalogJoyEvent2=" },
    { "daytona daytonase daytona93 daytonas daytonat daytonata daytonam daytonagtx",
      "VR1=View 1 (Red);VR2=View 2 (Blue);VR3=View 3 (Yellow);VR4=View 4 (Green)" },
    { "srallyc srallycb srallycc srallycdx srallycdxa", "VR1=View Change;VR2=;VR3=;VR4=" },
    { "indy500 indy500d indy500to stcc stccb stcca stcco sgt24h overrev overrevb overrevba",
      "VR1=View 1;VR2=View 2;VR3=;VR4=" },
    { "desert", "VR1=View 1 (Blue);VR2=View 2 (Green);VR3=View 3 (Red);VR4=;GearShiftUp=Shift;GearShiftDown=;"
                "AnalogJoyTrigger=Machine Gun;AnalogJoyTrigger2=Cannon;AnalogJoyEvent=;AnalogJoyEvent2=" },
    { "skytargt", "AnalogJoyTrigger=Machine Gun;AnalogJoyTrigger2=Missile;AnalogJoyEvent=;AnalogJoyEvent2=;ViewChange=View Change" },
    { "waverunr", "ViewChange=View;AnalogJoyTrigger=;AnalogJoyTrigger2=;AnalogJoyEvent=;AnalogJoyEvent2=;GearShiftUp=;GearShiftDown=" },

    // ---- Model 3
    { "fvipers2 fvipers2o", "Escape=" },

    // ---- System 32 and Multi 32: buttons 1-3 a player (Punch, Kick, Guard here)
    { "ga2 ga2u ga2j", "Punch=Attack;Kick=Jump;Guard=Magic;Escape=" },
    { "arabfgt arabfgtu arabfgtj spidman spidmanu spidmanj", "Punch=Attack;Kick=Jump;Guard=;Escape=" },
    { "holo", "Punch=Quick Tricks;Kick=Fierce Tricks;Guard=;Escape=" },
    { "svf svfo svs jleague jleagueo", "Punch=Pass A;Kick=Pass B;Guard=Shoot;Escape=" },
    { "dbzvrvs", "Punch=Left Attack;Kick=Right Attack;Guard=Jump / Dash;Escape=" },
    { "brival brivalj", "Punch=Weak Punch;Kick=Medium Punch;Guard=Strong Punch;Escape=Weak Kick;Button5=Medium Kick;Button6=Strong Kick" },
    { "darkedge darkedgej", "Punch=Weak Punch;Kick=Strong Punch;Guard=Jump;Escape=Weak Kick;Button5=Strong Kick" },
    { "harddunk harddunkj", "Punch=Pass;Kick=Shoot;Guard=;Escape=" },
    { "sonic sonicp", "Punch=Button;Kick=;Guard=;Escape=;AnalogJoyTrigger=;AnalogJoyTrigger2=;AnalogJoyEvent=;AnalogJoyEvent2=;"
                      "AnalogJoy2Trigger=;AnalogJoy2Trigger2=" },
    { "arescue arescueu arescuej", "AnalogJoyTrigger=Missile;AnalogJoyTrigger2=Rescue;AnalogJoyEvent=;AnalogJoyEvent2=" },
    { "radm radmu", "VR1=Light;VR2=Wiper;VR3=;VR4=;GearShiftUp=;GearShiftDown=" },
    { "scross scrossa scrossu", "VR1=Attack;VR2=Wheelie;VR3=;VR4=;GearShiftUp=;GearShiftDown=" },
    { "f1lap f1lapt f1lapj", "VR1=Overtake;VR2=;VR3=;VR4=" },
    { "orunners orunnersu orunnersj", "VR1=Music;VR2=Music <<;VR3=Music >>;VR4=" },
  };

  inline bool ListHas(const char *list, const std::string &name)
  {
    const size_t n = name.size();
    if (!n)
      return false;
    for (const char *p = list; *p; )
    {
      while (*p == ' ')
        p++;
      const char *end = p;
      while (*end && *end != ' ')
        end++;
      if (size_t(end - p) == n && std::strncmp(p, name.c_str(), n) == 0)
        return true;
      p = end;
    }
    return false;
  }

  // The game's (or its parent's) name for the input `id`: nullptr when the
  // table doesn't name it, "" when the game doesn't read it. `out` holds the name.
  inline const char *Name(const std::string &game, const std::string &parent, const char *id, std::string &out)
  {
    const std::string key = std::string(id) + "=";
    for (const std::string &name : { game, parent })
      for (const Entry &e : kEntries)
      {
        if (!ListHas(e.games, name))
          continue;
        for (const char *p = e.buttons; *p; )
        {
          const char *end = std::strchr(p, ';');
          if (!end)
            end = p + std::strlen(p);
          if (size_t(end - p) >= key.size() && std::strncmp(p, key.c_str(), key.size()) == 0)
          {
            out.assign(p + key.size(), end);
            return out.c_str();
          }
          p = *end ? end + 1 : end;
        }
        return nullptr;   // the game's entry, without this button
      }
    return nullptr;
  }

  // Player n's input (2-4) of a player 1 button: the same control on pad n
  // ("" when the button has none for that player)
  inline std::string OtherPlayer(const std::string &id, int player)
  {
    static const char *const players[] = { "Punch", "Kick", "Guard", "Escape", "Button5", "Button6" };
    for (const char *p : players)
      if (id == p)
        return id + char('0' + player);
    static const char *const pairs[][2] =
    {
      { "ShortPass", "ShortPass2" }, { "LongPass", "LongPass2" }, { "Shoot", "Shoot2" },
      { "AnalogJoyTrigger", "AnalogJoy2Trigger" }, { "AnalogJoyTrigger2", "AnalogJoy2Trigger2" },
    };
    if (player == 2)
      for (const auto &p : pairs)
        if (id == p[0])
          return p[1];
    return "";
  }

  // How many players the cabinet has (one pad each; their coins on the pads'
  // touchpads): 4 for the System 32 brawlers, 3 for SegaSonic, else 2
  inline int Players(const std::string &game, const std::string &parent)
  {
    for (const std::string &name : { game, parent })
    {
      if (ListHas("ga2 arabfgt spidman", name))
        return 4;
      if (name == "sonic")
        return 3;
    }
    return 2;
  }
}

#endif
