<p align="center">
  <img src="Docs/Images/PS5/logo.png" width="60%" alt="Supermodel for PlayStation 5" />
</p>

# Supermodel-PS5

**Sega Model 3, Model 2, Model 1 and System 32 arcade games on a jailbroken PS5**, by JJBurtenshaw.

Supermodel-PS5 runs [Supermodel](https://github.com/trzy/Supermodel), the Sega Model 3 arcade emulator, drawn with
Vulkan and opening on a shelf of the games' title screens. The shelf is the interface the Station apps share
([StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5), after
[SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex), built into the app.

Based on [Supermodel](https://github.com/trzy/Supermodel) by The Supermodel Team (Bart Trzynadlowski, Nik Henson,
Ian Curtis and others), and licensed like it under the [GPL-3.0](LICENSE).

> **No games are included.** You need your own ROM sets of games you own.

<p align="center">
  <img src="Docs/Images/PS5/shelf.jpg" width="49%" alt="The shelf in the Model 3 theme: Virtua Fighter 2's title screen in front, between Virtua Fighter and Virtua Fighter 3, over the synthwave sunset">
  <img src="Docs/Images/PS5/details.jpg" width="49%" alt="Sega Rally 2's details: its cabinet, board, maker, year, versions and a gameplay picture">
  <img src="Docs/Images/PS5/game-menu.jpg" width="49%" alt="The game menu over Daytona USA 2, with its save state slots">
  <img src="Docs/Images/PS5/gameplay.jpg" width="49%" alt="Gunblade NY running at the Model 2's own 57.5 frames a second">
</p>

## About Supermodel

Sega's Model 3 board (1996 to 1999) ran games such as Virtua Fighter 3, Scud Race, Daytona USA 2, Sega Rally 2 and
Star Wars Trilogy, using Real3D graphics hardware that home PCs only caught up with years later. Supermodel emulates it
from reverse engineering, since the hardware was never documented. Its Model 1, Model 2 and System 32 support is
largely based on MAME's work.

This repository only covers the PS5 port. For the emulator itself (its releases for Windows, macOS and Linux,
supported games, configuration, network play and its community), see
[Supermodel's own repository](https://github.com/trzy/Supermodel). Its full manual is also here in
[Docs/README.txt](Docs/README.txt).

## Highlights

- **Vulkan on the PS5**: drawing goes through RADV (Mihawk-99's PS5 port of Mesa's AMD driver). Model 3 uses
  tattoohanz's Vulkan renderer, and Model 1 and Model 2 are drawn on the GPU too. Output is 120 Hz with VRR, paced to
  the boards' own 57.524 Hz.
- **Model 3, Model 2, Model 1 and System 32 games**. The two-screen games (Multi 32, F1 Exhaust Note, Air Rescue)
  start on the left screen; the game menu's Screens shows both. OutRunners and Stadium Cross, with a screen for each
  player, show as many as there are players.
- **A shelf instead of a ROM list**: one entry per game, its ROM sets in a version menu, with title screens, details,
  settings and translations.
- **DualSense controls**: every game's buttons named, per-game remapping, Invert left/right and up/down. Light guns are
  aimed with the motion sensor, with crosshairs and calibration tips, and Star Wars Trilogy's flight stick follows it
  too. Force feedback uses the controller's motors, the adaptive triggers feel like pedals or a gun's trigger
  (Settings > Controls > Trigger effects), and R1/L1 shift 4-speed gearboxes in sequence. Twin-stick games
  such as Virtual-On have stick macros, and up to 4 players are supported.
- **Split screen for 2 to 4 players**: 26 games that linked their cabinets in the arcade, such as Daytona USA, Scud Race
  and Virtua Racing, with a controller for each player ([the games](#split-screen)).
- **Logitech G29 racing wheel** with force feedback, in the games and in the menus ([how it works](#racing-wheel)).
- **Screenshots**: the game menu's Screenshot keeps the game's picture as its title screen on the shelf, as its picture
  in Details, or as a file.
- **NVRAM settings**: Region (USA by default), Standalone cabinet and Uncensored mode, applied right away or as each
  game starts.

## Also in the app

- **Games on NFS shares**, listed beside the console's own, as well as folders of your own on the console or a USB
  drive (Settings > System > Games folders).
- **Themes**: Model 3, the app's own synthwave sunset after Supermodel's logo, plus Real3D, Neon Arcade, Sunset,
  Midnight (true black for OLED screens) and Silver. Your own themes can go in `/data/supermodel/themes/`.
- **Button help**: as each game starts, its buttons show at the bottom left for a few seconds (or not at all).
- **Reset and Quit to shelf ask first**: press Cross to go ahead, so a stray press loses nothing.

## What's new

In 1.3.0:

- **Split screen for 2 to 4 players** on linked cabinets, in 26 games of all four boards. It's on Auto at first: switch
  on a second controller before you start one of them, and there's a screen for each player.
- **Force feedback on the Logitech G29**, its strength set with the red dial. Pressing the dial puts in a coin, and the
  wheel works the shelf, the settings and the game menu.
- **Trigger effects**: L2 and R2 feel like pedals in the driving games and like a gun's trigger in the light gun games.
- **Harley-Davidson's intro** has its full brightness, and its scenes fade in from white as they should.
- **Holding Options no longer quits**: Quit to shelf is in the game menu (L3 + R3).

Every version's changes are in the [release notes](ps5/release-notes.md).

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) or kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts Supermodel on the
  home screen from `/data/homebrew/PPSA99033/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.
- **Your own ROM sets**, the ones Supermodel supports (MAME's sets of the same names).

> **No ROMs, NVRAM or game pictures are included with Supermodel-PS5, and none will be provided.**

## Getting started

1. **Download** `Supermodel-PS5-v<version>.zip` (for example `Supermodel-PS5-v1.0.0.zip`) from the
   [latest release](../../releases/latest) and extract it: it holds the `PPSA99033` folder.
2. **Install the app**: copy the `PPSA99033` folder to `/data/homebrew/` over FTP, then set its permissions to `777`
   (in FileZilla: right-click the folder → *File permissions* → `777`, recurse into subdirectories). Without this, the PS5
   says *"Can't start the game or app"* (CE-107750-0).
3. **Restart ShadowMountPlus** (or the console). Supermodel appears on the home screen.
4. **Start Supermodel once.** It creates its folders in `/data/supermodel/` and opens a short setup.
5. **Add your ROM sets** to `/data/supermodel/roms/`, zipped, named as MAME names them
   (`ps5/copy-supermodel-roms.bat` picks Supermodel's sets out of a MAME folder):
   ```text
   /data/supermodel/roms/vf3.zip
   /data/supermodel/roms/srally2.zip
   ```
6. **Restart Supermodel.** The shelf opens with your games.

### Folders

```text
/data/homebrew/PPSA99033/     the app
/data/supermodel/
├── roms/                     your ROM sets
├── config/                   Supermodel.ini, Games.xml
├── nvram/                    each game's NVRAM
├── saves/                    save states
├── screenshots/              pictures saved from the game menu
├── covers/, art/             title screens and Details pictures of your own
├── themes/                   your own themes
├── cache/                    games copied from NFS shares while they play
├── log/                      the logs (send them with bug reports)
└── SupermodelShelf.ini       the shelf's settings
```

Games on an NFS share (Settings > System > NFS shares) are listed beside the console's. When you start one, it's
copied to `cache/nfs-games/` for that session and removed when the shelf opens again.

## Pictures on the shelf

Each game shows its title screen. The shelf looks for it in a `media/` folder in the ROMs folder or the folder above
it, on the console or on the NFS share, as [Skraper](https://www.skraper.net/) saves it:

- It checks `media/screenshottitle/` (Skraper's title screens) first, then `media/titlescreens/`, `media/titles/`,
  `media/screenshot/`, `media/screenshots/`, `media/snap/` and `media/snaps/`.
- A picture can be named after the ROM set (`doa.png`, `doa.jpg`), or after the game's title with each character that
  isn't a letter or digit replaced by `_` (`Dead_or_Alive.png`).

The gameplay picture in Details is looked for the same way, in `media/screenshot/`, `media/screenshots/` and
`media/snap/`. Pictures taken from the game menu are kept on the console:

| Game menu > Screenshot | Saved as |
|---|---|
| Use on the shelf | `/data/supermodel/covers/custom/<Title_Name>.png` |
| Use in Details | `/data/supermodel/art/snaps/<set>.png` |
| Just save it | `/data/supermodel/screenshots/` |

Copy them to the share's `media/screenshottitle/` and `media/screenshot/` folders, and every console using the share
shows them.

## Controls

Each game's buttons are named in Settings > Controls, and can be remapped for each game.

| DualSense | Arcade |
|---|---|
| Touchpad | insert a coin |
| Options | Start |
| D-pad up, with **Enable Test Menu** on | the board's Test button |
| D-pad down, with **Enable Test Menu** on | the board's Service button |
| L3 + R3, held | the game menu |

**The game menu**: save states, Enable Test Menu, buttons, screens (the two-screen games), screenshot,
settings, reset and quit to shelf. **Enable Test Menu** is off for every game at first and kept for each game: on, a
press of D-pad up is the board's Test button and a press of D-pad down its Service button; off, the D-pad presses
neither.

### Split screen

In these games each player gets a linked cabinet of their own, with a controller and a part of the screen each: 2 players
side by side, 3 or 4 in the corners.

| Board | Games |
|---|---|
| Model 3 | Daytona USA 2, Dirt Devils, Harley-Davidson, Le Mans 24, Scud Race, Sega Rally 2, Ski Champ, Spikeout, Spikeout Final Edition, Virtual-On Oratorio Tangram |
| Model 2 | Daytona USA, Indy 500, Manx TT Superbike, Motor Raid, Over Rev, Sega Rally Championship, Sega Touring Car Championship, Super GT 24h, Virtual-On |
| Model 1 | Virtua Formula, Virtua Racing, Wing War |
| System 32 | F1 Super Lap, OutRunners, Rad Rally, Stadium Cross (2 players) |

- **Settings > Controls > Split screen**: Auto (the default) gives a screen to each controller connected when the game
  starts. Off, 2, 3 or 4 players set the number yourself. A change is used from the next game start, or after Reset in
  the game menu.
- **To join in**, each player puts in a coin (the touchpad) and presses Options.
- **Virtual-On and Wing War** are two separate duels with 3 or 4 players.
- **Other versions** of these games mostly link too, such as Daytona USA 2 Power Edition and Scud Race Plus. The shelf's
  Players shows how many can play.
- **Save states** don't work on a split screen. Its settings and scores are kept apart from the game's normal ones.

### Racing wheel

A **Logitech G29** (its switch on **PS4** or **PS5**) is found by itself in the games driven with a wheel or handlebars, and is
player 1's controller there as well as the DualSense: the steering, the pedals and its buttons, the paddles shifting
gears as R1 and L1 do. Other games leave it alone. Plug it in and let it finish its calibration spin before starting a
game. The steering turns 270 degrees lock to lock; change `WheelRange` in `config/Supermodel.ini`
for more or less, or set `Wheel = 0` to leave the wheel alone.

**Force feedback**: the game's own drive board turns the wheel, as on the cabinet: its pull, its centring spring and
its vibration, sent straight to the wheel over USB. As each game finds the wheel its RPM lights flash for a second,
which shows the wheel is taking the commands. `WheelForce` (0 to 100, 60 by default) sets the strength, 0 turns it
off, and `WheelForceInvert = 1` is for a wheel that pulls the wrong way. Turning the red dial during a game changes the
strength by 10 % a click, clockwise up: it shows on screen until the dial rests for 3 seconds, and on the RPM lights,
and is kept for next time.

**On the wheel**: pressing the red dial (Enter) inserts a coin, and the wheel's D-pad and buttons work the shelf, the
settings and the game menu. Hold L3 + R3 on the wheel, or + and − beside the red dial, to open the game menu during a
race; Cross confirms and Circle goes back. Don't run the WheelPad payload at the same time: it takes the wheel over and shows it as a DualSense instead.

## Settings worth knowing

- **Settings > Controls > Region**: the country stored in Model 3 games' NVRAM (USA by default). Apply region to saved
  games also updates games that already have saves.
- **Settings > Controls > Game menu > Help when a game starts**: the buttons at the bottom left as a game starts, for
  a few seconds or not at all.
- **Settings > Controls > Trigger effects**: Automatic (the default) makes L2 and R2 feel like pedals in the driving
  games and a gun's trigger in the light gun games. Click, Light click, Firm and Buzz give every game that feel, and Off
  none.
- **Settings > Library > Hide games that don't work**: on by default (Power Sled, NetMerc, Wing War R360).
- **Settings > System > Games folders** and **NFS shares**: where else to look for games.

## Known limitations

- Power Sled, NetMerc and Wing War R360 don't work yet, and are hidden by default.
- F1 Exhaust Note's second player has coin and start, but no wheel or pedals yet.
- For anything about the emulation itself (which games run, and how well), see
  [Supermodel's own repository](https://github.com/trzy/Supermodel).

When reporting a problem, send `/data/supermodel/log/`: `Supermodel.log`, `SupermodelShelf.log` and the console
output from the last two runs (`console.txt`, `console.prev.txt`). To log timings every 2 seconds and every button
press, set `PerfLog = 1` in `config/Supermodel.ini`.

## Building from source

On Linux or WSL (Ubuntu 24.04), clone [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5) beside this
repository (its `main` branch: the shelf is built from it), sign in to `gh` (`gh auth login`), then:

```bash
ps5/build.sh ../StubStation-PS5        # -> dist/Supermodel-PS5-v<version>.zip; RC=1 ps5/build.sh ... for a release candidate
```

The first run fetches and builds StubStation's dependencies there. It then builds the shelf, cross-compiles
Supermodel, links it with RADV and signs it, the version from `ps5/VERSION`. More detail is in
[ps5/vulkan/README.md](ps5/vulkan/README.md). Every pull request is also built on GitHub (the **Build** workflow), its
zip under the run's Artifacts.

To publish a release, put the version in `ps5/VERSION` and its notes at the top of `ps5/release-notes.md` (first line
`## <version>`), commit and push to `main`, build, then run `ps5/release.sh`.

## Credits

- **Supermodel-PS5**: JJBurtenshaw.
- **[Supermodel](https://github.com/trzy/Supermodel)**, the emulator: The Supermodel Team (Bart Trzynadlowski, Nik
  Henson, Ian Curtis and others). Its Model 1, Model 2 and System 32 support is largely based on code from
  [MAME](https://www.mamedev.org) by Aaron Giles, Andreas Naive, Angelo Salese, Ariane Fugmann, David Haywood, ElSemi,
  Ernesto Corvi, Farfetch'd, Matthew Daniels, Miguel Angel Horna, Morten Shearman Kirkegaard, Olivier Galibert, Peter
  Wilhelmsen, R. Belmont, Robbbert, Samuel Neves, smf and Ville Linde, under the BSD 3-Clause License (the full notice
  is in the Acknowledgments section of [Docs/README.txt](Docs/README.txt)).
- **Vulkan**: tattoohanz's Vulkan renderer for Supermodel, and RADV (Mesa) ported to the PS5 by Mihawk-99.
- **The shelf**: [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5)'s interface, after
  [SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex.
- **Racing wheel**: how the console reports a G29 was found by Shadow1363's
  [WheelSupport](https://github.com/Shadow1363/WheelSupport) (GPL-3.0) and thenayr's
  [VIVR](https://github.com/thenayr/vivr) (GPL-3.0). Its force feedback over USB is adapted from VIVR's, which follows
  [OmniPad-PS5](https://github.com/diegobarbosaa/OmniPad-PS5).
- The Lapy helper (MIT), for unlocking storage.

**Made with AI.** The PS5 port was written with Anthropic's Claude, directed and tested on a PS5 by JJBurtenshaw.

## Legal

Supermodel is copyright 2003-2026 The Supermodel Team and distributed under the
GNU General Public License, version 3 ([Docs/LICENSE.txt](Docs/LICENSE.txt)); this port is under the same license,
GPL-3.0 (see [LICENSE](LICENSE)). No game is included: use ROM sets
of your own. It is not affiliated with Sega or Sony. Sega, Model 3 and the games' names are trademarks of Sega;
PlayStation and PS5 are trademarks of Sony Interactive Entertainment.
