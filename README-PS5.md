# Supermodel for PS5

A port of [Supermodel](https://github.com/trzy/Supermodel) (GPL-3.0) to jailbroken PS5
consoles. It draws with Vulkan through RADV, Mihawk-99's port of Mesa's AMD driver, and
opens on a shelf of the games' title screens: StubStation-PS5's interface, built into the app.

It plays the Model 3 games, and Model 1, Model 2 and System 32 games too (Multi 32's two
screens, or the left one alone). No ROMs, NVRAM or game pictures are included: use your own.

## Building

On Ubuntu 24.04 / WSL, with a [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5)
checkout on its `supermodel-embed` branch and its `make deps` run:

    bash ps5/vulkan/build-vk.sh ~/StubStation-PS5 0.3.0

It builds the shelf (`tools/build-embedded.sh` there), cross-compiles Supermodel, links it with
RADV and signs it. The zip is `build-vk/emulator/delivery/supermodel-ps5-vk-<version>.zip`.

The OpenGL route (`ps5/build-all.sh`, `ps5/patches/`, `Makefiles/Makefile.PS5`) is the earlier
port, kept for reference.

## On the console

- App: `/data/homebrew/PPSA99033`
- Data: `/data/supermodel/`
  - `ROMs/`: your ROM sets (`ps5/copy-supermodel-roms.bat` picks Supermodel's out of a MAME folder)
  - `Config/Supermodel.ini`, `Config/Games.xml`
  - `NVRAM/`, `Saves/`, `Screenshots/`, `Log/`
  - the shelf's own: `SupermodelShelf.ini`, `covers/`, `themes/`, `cache/`
- Games on an NFS share are listed beside the console's (shelf Settings > System > NFS shares).

## Playing

- {L3} + {R3}: the game menu (save states, insert coin, buttons, screenshot, settings, quit to shelf).
- Free play is on by default: Start puts a coin in first.
- Settings > Controls > Region: the country Model 3 games keep in their NVRAM (USA by default).
- Settings > Library > Hide games that don't work: on by default (Power Sled, NetMerc).
