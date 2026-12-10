# Supermodel for PS5

A port of [Supermodel](https://github.com/trzy/Supermodel) (GPL-3.0) to jailbroken PS5
consoles. It draws with Vulkan through RADV, Mihawk-99's port of Mesa's AMD driver, and
opens on a shelf of the games' title screens: StubStation-PS5's interface, built into the app.

It plays the Model 3 games, and Model 1, Model 2 and System 32 games too (Multi 32's two
screens, or the left one alone). No ROMs, NVRAM or game pictures are included: use your own.

## What's new

Since the first release candidates:

- **System 32 runs much faster**: the CPU mixes its picture (the PS5's graphics driver was slow at it), about 4x faster
  in Rad Mobile; Dark Edge and Air Rescue too.
- **Model 2 runs much faster**: the geometry chip skips its idle waiting and the sound runs on its own core. Last Bronx
  is at full speed (13 ms a frame, from 18.5), INDY 500 has room to spare.
- **Model 3 physics fixed**: the PS5 starts threads with denormals flushed, which left Sega Rally 2 and Emergency Call
  Ambulance with almost nothing on the track; every thread now uses IEEE denormals.
- **Every game's buttons have names** in the game menu's Buttons page (no more "Button 1/2/3"), with Invert left/right
  and Invert up/down for each game; Burning Rival's and Dark Edge's last kicks on R1 and R2, Desert Tank aimed with the
  left stick and driven with the right, Jurassic Park's and Ocean Hunter's gun centred.
- **NVRAM menu**: Region, Standalone cabinet and Uncensored mode, applied now or as each game starts.
- **Force feedback** on the DualSense's motors, and the 4-speed gearboxes shifted in sequence with R1 and L1.
- **Air Rescue USA loads**: the World set (`arescue.zip`) is the parent, as in MAME; keep it beside `arescueu.zip`.
- **The shelf** is StubStation-PS5's interface, now shared with every Station app: its own themes (and custom ones in
  `themes/`), pictures taken in a game kept for the shelf, and a home screen and loading picture of its own.

## Building

On Ubuntu 24.04 / WSL, with a [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5)
checkout (its `main` branch) and its `make deps` run:

    bash ps5/vulkan/build-vk.sh ~/StubStation-PS5 1.0.0

It builds the shelf (`tools/build-embedded.sh` there), cross-compiles Supermodel, links it with
RADV and signs it. The zip is `build-vk/emulator/delivery/supermodel-ps5-<version>.zip`.

The OpenGL route (`ps5/build-all.sh`, `ps5/patches/`, `Makefiles/Makefile.PS5`) is the earlier
port, kept for reference.

## On the console

- App: `/data/homebrew/PPSA99033`
- Data: `/data/supermodel/`
  - `roms/`: your ROM sets (`ps5/copy-supermodel-roms.bat` picks Supermodel's out of a MAME folder)
  - `config/Supermodel.ini`, `config/Games.xml`
  - `nvram/`, `saves/`, `screenshots/`, `log/` (all lowercase: an older build's `Config`, `ROMs`... are moved there as it starts)
  - the shelf's own: `SupermodelShelf.ini`, `covers/`, `themes/`, `cache/`
- Games on an NFS share are listed beside the console's (shelf Settings > System > NFS shares). A game
  started from the share is copied to `cache/nfs-games/` for its play, and removed when the shelf opens again.

## Pictures on the shelf

Each game shows its title screen. The shelf looks for it beside the ROMs (on the console or on the
NFS share), in a `media/` folder in the ROMs folder or the one above it:

- `media/screenshottitle/` (Skraper's title screens), then `media/titlescreens/`, `media/titles/`,
  `media/screenshot/`, `media/screenshots/`, `media/snap/`, `media/snaps/`
- named after the ROM set (`doa.png`, `doa.jpg`), after the game's title with each character that
  isn't a letter or digit as `_` (`Dead_or_Alive.png`, `Spider_Man__The_Videogame.png`), or as the
  game menu's Just save it names them (`doa-20261207-183512.png`; with several, the newest)

The gameplay picture in Details is looked for the same way in `media/screenshot/` (then `media/screenshots/`,
`media/snap/`).

Pictures taken in a game (game menu > Screenshot) are kept on the console under those names: Use on
the shelf in `/data/supermodel/covers/custom/<Title_Name>.png`, Use in Details in
`/data/supermodel/art/snaps/<set>.png`, Just save it in `/data/supermodel/screenshots/`. Copy them to
the share's `media/screenshottitle/` and `media/screenshot/` as they are, and every console using the
share shows them. (Supermodel's own screenshot key writes `Screenshot_<date>.bmp`, which names no
game: those can't be matched.)

## Playing

- As a game starts, its buttons are shown at the bottom left for a few seconds (Settings > Controls >
  Help when a game starts: 3 to 15 seconds, or Off).
- Touchpad: insert a coin. Options: Start. D-pad up (hold 1 s): the board's Test button (its test menu; D-pad down then moves).
- L3 + R3 (hold): the game menu (save states, insert coin, buttons, screenshot, settings, quit to shelf).
- Settings > Controls > Region: the country Model 3 games keep in their NVRAM (USA by default);
  Apply region to saved games writes it into those already saved.
- Settings > Library > Hide games that don't work: on by default (Power Sled, NetMerc, Wing War R360).

## Reporting a problem

`/data/supermodel/log/` holds `Supermodel.log` and `SupermodelShelf.log`, and the console's output
of the last two runs (`console.txt`, `console.prev.txt`). For timings every 2 seconds and each button
press in the console, set `PerfLog = 1` in `config/Supermodel.ini`.
