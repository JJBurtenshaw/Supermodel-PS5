<p align="center">
  <img src="Docs/Images/PS5/logo.png" width="60%" alt="Supermodel for PlayStation 5" />
</p>

# Supermodel for PS5

A port of [Supermodel](https://github.com/trzy/Supermodel), the Sega Model 3 arcade emulator, to jailbroken PS5
consoles. It plays Model 3 games, plus the Model 1, Model 2 and System 32 games Supermodel supports, from a shelf of
their title screens. No ROMs, NVRAM or game pictures are included: use your own.

<p align="center">
  <img src="Docs/Images/PS5/shelf.png" width="100%" alt="The shelf: each game's title screen, with Sega Rally 2 in the middle" />
</p>
<p align="center">
  <img src="Docs/Images/PS5/details.png" width="49%" alt="A game's details: its board, maker, year, versions and a screenshot" />
  <img src="Docs/Images/PS5/game-menu.png" width="49%" alt="The game menu over Sega Water Ski: save states, buttons, screenshot and settings" />
</p>
<p align="center">
  <img src="Docs/Images/PS5/virtua-fighter-3.png" width="100%" alt="Virtua Fighter 3 running on the PS5" />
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

## Features

- **Vulkan on the PS5**: drawing goes through RADV (Mihawk-99's PS5 port of Mesa's AMD driver). Model 3 uses
  tattoohanz's Vulkan renderer, and Model 1 and Model 2 are drawn on the GPU too. Output is 120 Hz with VRR, paced to
  the boards' own 57.524 Hz.
- **Model 3, Model 2, Model 1 and System 32 games**, with Multi 32 games on both screens or the left one alone.
- **A game shelf instead of a ROM list**: [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5)'s
  interface is built into the app. It shows one entry per game, with its ROM sets in a version menu, title screens,
  details, settings and translations.
- **Themes**: Model 3, the app's own synthwave sunset after Supermodel's logo, plus Real3D, Neon Arcade, Sunset,
  Midnight (true black for OLED screens) and Silver. Your own themes can go in `/data/supermodel/themes/`.
- **Where games can be**: `/data/supermodel/roms/`, folders of your own by full path, on the console or a USB drive
  (Settings > System > Games folders), and NFS shares on your network (Settings > System > NFS shares).
- **Drives**: Settings > About > Drives lists the console's storage, the extended storage and USB drives with their
  free space and games. The app unlocks storage access by itself at start, through etaHEN or the bundled Lapy helper.
- **Speed**:
  - System 32 mixes its picture on the CPU, about 4x faster in Rad Mobile; Dark Edge and Air Rescue also benefit.
  - Model 2's geometry chip skips idle waits and its sound runs on its own core, so Last Bronx runs at full speed.
- **Fixes for the PS5**: the PS5 starts threads with denormal floats flushed to zero, so every emulation thread now
  restores normal IEEE behaviour. That brought back the missing track geometry in Sega Rally 2 and Emergency Call
  Ambulance.
- **DualSense controls**:
  - Every game's buttons are named, with per-game remapping and Invert left/right and up/down.
  - Light guns are aimed with the motion sensor, with crosshairs and calibration tips.
  - Force feedback uses the controller's motors, and R1/L1 shift 4-speed gearboxes in sequence.
  - Twin-stick games such as Virtual-On have stick macros, and up to 4 players are supported.
- **Game menu** (hold L3 + R3): save states, insert coin, buttons, screens (Multi 32), screenshot, settings, reset and
  quit to shelf. Reset and Quit to shelf ask first: press X to go ahead, so a stray press loses nothing.
- **Screenshots**: the game menu's Screenshot keeps the game's picture as its title screen on the shelf, as its picture
  in Details, or as a file in `/data/supermodel/screenshots/`.
- **Button help**: as each game starts, its buttons show at the bottom left for a few seconds (or not at all:
  Settings > Controls > Game menu > Help when a game starts).
- **NVRAM settings**: Region (USA by default), Standalone cabinet and Uncensored mode, applied right away or as each
  game starts.
- **Games from an NFS share**, listed beside the console's own. A parent set brings its clones with it.

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) or kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts Supermodel on the
  home screen from `/data/homebrew/PPSA99033/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.
- **Your own ROM sets**, the ones Supermodel supports (MAME's sets of the same names).

## Installing

1. Download the [latest release](https://github.com/JJBurtenshaw/Supermodel-PS5/releases/latest)'s
   `Supermodel-PS5-v<version>.zip` and extract it.
2. Copy the `PPSA99033` folder to `/data/homebrew/` over FTP. Then set its permissions to `777`, including everything
   inside it.
3. Restart ShadowMountPlus (or the console) and start Supermodel once. It creates `/data/supermodel/`.
4. Put your ROM sets in `/data/supermodel/roms/`. `ps5/copy-supermodel-roms.bat` picks Supermodel's sets out of a
   MAME folder.

### Folders on the console

- `/data/homebrew/PPSA99033`: the app
- `/data/supermodel/`
  - `roms/`: your ROM sets
  - `config/Supermodel.ini`, `config/Games.xml`
  - `nvram/`, `saves/`, `screenshots/`, `log/`
  - the shelf's own files: `SupermodelShelf.ini`, `covers/`, `themes/`, `cache/`

Games on an NFS share (shelf Settings > System > NFS shares) are listed beside the console's. When you start one, it's
copied to `cache/nfs-games/` for that session and removed when the shelf opens again.

## Playing

- When a game starts, its buttons are shown at the bottom left for a few seconds (Settings > Controls > Help when a
  game starts).
- Touchpad: insert a coin. Options: Start. Hold D-pad up for 1 second: the board's Test button.
- Hold L3 + R3: the game menu.
- Settings > Controls > Region sets the country stored in Model 3 games' NVRAM. Apply region to saved games also
  updates games that already have saves.
- Settings > Library > Hide games that don't work is on by default (Power Sled, NetMerc, Wing War R360).

## Pictures on the shelf

Each game shows its title screen. The shelf looks for it in a `media/` folder in the ROMs folder or the folder above
it, on the console or on the NFS share:

- It checks `media/screenshottitle/` (Skraper's title screens) first, then `media/titlescreens/`, `media/titles/`,
  `media/screenshot/`, `media/screenshots/`, `media/snap/` and `media/snaps/`.
- A picture can be named after the ROM set (`doa.png`, `doa.jpg`), or after the game's title with each character that
  isn't a letter or digit replaced by `_` (`Dead_or_Alive.png`).

The gameplay picture in Details is looked for the same way, in `media/screenshot/`, `media/screenshots/` and
`media/snap/`. Pictures taken from the game menu are kept on the console:

- **Use on the shelf**: `/data/supermodel/covers/custom/<Title_Name>.png`
- **Use in Details**: `/data/supermodel/art/snaps/<set>.png`
- **Just save it**: `/data/supermodel/screenshots/`

Copy them to the share's `media/screenshottitle/` and `media/screenshot/` folders, and every console using the share
shows them.

## Building

On Ubuntu 24.04 or WSL, clone [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5) beside this
repository (its `main` branch: the shelf is built from it), sign in to `gh` (`gh auth login`), then:

    ps5/build.sh ../StubStation-PS5        # RC=1 ps5/build.sh ... for a release candidate

The first run fetches and builds StubStation's dependencies there. It then builds the shelf, cross-compiles
Supermodel, links it with RADV and signs it: `dist/Supermodel-PS5-v<version>.zip`, the version in `ps5/VERSION`.
More detail is in [ps5/vulkan/README.md](ps5/vulkan/README.md). Every pull request is also built on GitHub (the
**Build** workflow), its zip under the run's Artifacts.

To publish a release, put the version in `ps5/VERSION` and its notes at the top of `ps5/release-notes.md` (first line
`## <version>`), commit and push to `main`, build, then run `ps5/release.sh`.

The OpenGL route (`ps5/build-all.sh`, `ps5/patches/`, `Makefiles/Makefile.PS5`) is the earlier port, kept for
reference.

## Reporting a problem

`/data/supermodel/log/` holds `Supermodel.log`, `SupermodelShelf.log` and the console output from the last two runs
(`console.txt`, `console.prev.txt`). To log timings every 2 seconds and every button press, set `PerfLog = 1` in
`config/Supermodel.ini`.

## Credits and license

Supermodel is copyright 2003-2026 The Supermodel Team and distributed under the
[GNU General Public License](Docs/LICENSE.txt). This port is under the same license.

Parts of Supermodel, mainly the Sega Model 1 and Model 2 support, are based on code from [MAME](https://www.mamedev.org)
by Aaron Giles, Andreas Naive, Angelo Salese, Ariane Fugmann, David Haywood, ElSemi, Ernesto Corvi, Farfetch'd,
Matthew Daniels, Miguel Angel Horna, Morten Shearman Kirkegaard, Olivier Galibert, Peter Wilhelmsen, R. Belmont,
Robbbert, Samuel Neves, smf and Ville Linde. Their code was made available under the BSD 3-Clause License, and the full
notice is in the Acknowledgments section of [Docs/README.txt](Docs/README.txt).

The PS5 port uses RADV (Mesa, ported to the PS5 by Mihawk-99), tattoohanz's Vulkan renderer for Supermodel,
StubStation-PS5's interface (after [SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex), and the
Lapy helper (MIT) for unlocking storage. The PS5 port is by JJBurtenshaw.
