## 1.0.0

The first release of Supermodel for jailbroken PS5 consoles, drawn with Vulkan and opening on a shelf of the games'
title screens.

- **Model 3, Model 2, Model 1 and System 32 games**, the two-screen games (Multi 32, F1 Exhaust Note, Air Rescue) on the left screen, or both from the in-game menu
- **Vulkan on the PS5** through RADV: 120 Hz output with VRR, paced to the boards' own 57.524 Hz
- **A game shelf** after StubStation-PS5's: one entry per game with its ROM sets in a version menu, title screens,
  details, themes, settings and translations
- **Themes**: Model 3, the app's own synthwave sunset, plus Real3D, Neon Arcade, Sunset, Midnight and Silver
- **Games folders**: folders of your own to look for games in, by full path (Settings > System > Games folders), as
  well as `/data/supermodel/roms` and NFS shares
- **DualSense controls**: every game's buttons named, per-game remapping, Invert left/right and up/down, light guns
  aimed with the motion sensor, force feedback, sequential gear shifting on R1/L1 and up to 4 players
- **Game menu** (hold L3 + R3): save states, insert coin, Enable Test Menu, buttons, screens, screenshot, settings,
  reset and quit to shelf, with Reset and Quit to shelf confirmed with X
- **Enable Test Menu** (the game menu, off for every game at first): D-pad up presses the board's Test button and
  D-pad down its Service button
- **Screenshots** kept as a game's title screen on the shelf, its picture in Details, or a file
- **Button help** at the bottom left as each game starts (Settings > Controls > Help when a game starts)
- **NVRAM settings**: Region (USA by default), Standalone cabinet and Uncensored mode

Needs a jailbroken PS5 with etaHEN or kstuff, and ShadowMountPlus. Install: copy the `PPSA99033` folder to `/data/homebrew/` and set its permissions to `777`, then put your ROM sets in
`/data/supermodel/roms/`. No ROMs, NVRAM or game pictures are included: use your own.

Credits: the Supermodel team (Bart Trzynadlowski, Nik Henson, Ian Curtis and others), MAME's developers for the
Model 1, Model 2 and System 32 work Supermodel builds on, tattoohanz's Vulkan renderer, StubStation-PS5's interface
after SwanStationPS5 by AngelXex, and RADV (Mesa) ported to the PS5 by Mihawk-99. GPL-3.0.
