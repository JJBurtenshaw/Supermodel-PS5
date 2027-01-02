## 1.3.0

- **Split screen for 2 to 4 players**, on linked cabinets: a controller and a part of the screen each, in 26 games.
  Settings > Controls > Split screen is on Auto at first: as many players as controllers connected when the game starts.
  Each player puts in a coin (the touchpad) and presses Options. Save states don't work on a split screen
  - Model 3: Daytona USA 2, Dirt Devils, Harley-Davidson, Le Mans 24, Scud Race, Sega Rally 2, Ski Champ, Spikeout,
    Spikeout Final Edition and Virtual-On Oratorio Tangram
  - Model 2: Daytona USA, Indy 500, Manx TT Superbike, Motor Raid, Over Rev, Sega Rally Championship, Sega Touring Car
    Championship, Super GT 24h and Virtual-On
  - Model 1: Virtua Formula, Virtua Racing and Wing War
  - System 32: F1 Super Lap, OutRunners, Rad Rally and Stadium Cross (2 players)
  - Most other versions of these games too, such as Daytona USA 2 Power Edition and Scud Race Plus. The shelf's Players
    shows how many can play
- **Force feedback on the Logitech G29**: the game's own drive board turns the wheel, as on the cabinet. Turn the red
  dial during a game to set the strength, 10 % a click, down to off; it's kept for next time
- **More on the G29**: pressing the red dial puts in a coin, and the wheel's D-pad and buttons work the shelf, the
  settings and the game menu, and holding its L3 + R3 (or + and − beside the dial) opens the game menu
- **Trigger effects** (Settings > Controls): L2 and R2 firm up like pedals in the driving games and click like a gun's
  trigger in the light gun games. Or pick Click, Light click, Firm, Buzz or Off. Not tested
  yet on controllers 3 and 4
- **Harley-Davidson's intro fixed**: the floor and lights were too dark, and its scenes now fade in from white over the
  whole screen. Other Model 3 games with see-through surfaces or fades like these may look brighter too
- **Virtual-On Oratorio Tangram** starts much faster: its INITIALIZING screen takes about a ninth of the time
- **Daytona USA** no longer vibrates the controller for about the first minute while its wheel board sets itself up
- **NFS shares**: a game starts sooner, as its other versions are copied only when its own zip lacks something
- **Holding Options no longer quits**: Quit to shelf is in the game menu (L3 + R3)

## 1.2.1

- Adding an NFS share starts from a plain example address, the one the help text shows

## 1.2.0

- **Motion controls in Star Wars Trilogy**: the flight stick follows where the controller points, as the light guns'
  aim does. L3 centres it, the left stick still works (pushed, it takes over), and Aim with (in the game menu and
  Settings > Controls) switches between motion and the left stick. Invert up/down turns the motion over too
- **Per-game settings**: the shelf's Settings > This game now changes Supermodel's picture, sound and controls settings
  for one game (all its versions): Widescreen, Wide background, Stretch, Supersampling, 2D upscaling, CRT colours, Frame
  rate, Show frame rate, Invert stick up and down, Vibration, Crosshairs, Aim with and both volumes. They're kept in
  `config/GameSettings.ini`, and Square (Use all-games settings) takes them away

## 1.1.0

- **Logitech G29 racing wheel** (its switch on PS4) as player 1's controller in the games driven with a wheel or
  handlebars: steering, pedals and buttons, the paddles shifting as R1 and L1 do. `Wheel = 0` in
  `config/Supermodel.ini` turns it off, `WheelRange` sets the lock to lock
- **Player 2's light gun** on the second DualSense, aimed with its motion sensor as player 1's
- **Enable Test Menu** in the game menu, off for every game at first: D-pad up presses the board's Test button and
  D-pad down its Service button
- **Insert coin** left out of the game menu: the touchpad puts a coin in
- **Loading screen** while a game is copied from an NFS share and its ROMs load
- **Players** shown for each game on the shelf
- **Clear all local covers** also clears the covers and screenshots you picked yourself
- **Buttons fixed**: Sky Target's view change is on Square (Cross fired a missile and changed the view); Harley-Davidson's
  music on Triangle and rear brake on Square; Wing War's smoke on L1 and its four views on Square, Triangle, Circle and
  R1; Star Wars Arcade's button 3 on L1 (L2 is the throttle). The Buttons screen no longer lists buttons a game doesn't
  read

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
- **Game menu** (hold L3 + R3): save states, Enable Test Menu, buttons, screens, screenshot, settings,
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
