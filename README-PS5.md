# Supermodel for PS5 (homebrew)

Private work-in-progress port of [Supermodel](https://github.com/trzy/supermodel)
(GPL-3.0) to jailbroken PS5 consoles, rendering through the homebrew
[PS5 OpenGL 4.6 driver](https://github.com/darkxex/ps5-opengl) and its SDL2 bridge.

Branch `main` is upstream `master` plus the PS5 changes.

- `.github/workflows/ps5-opengl-sdk.yml` builds the OpenGL SDK from public sources.
- No ROMs are included. Supply your own.

## Building

On Ubuntu 24.04 / WSL, with the PS5 Native SDL2 Starter checked out and `make deps` run in it,
and the SDK release from this repo extracted:

    ps5/build-all.sh ~/PS5-Native-SDL2-Starter ~/ps5-opengl-gl46 0.1.0

It builds the driver's SDL2 bridge, cross-compiles Supermodel (`Makefiles/Makefile.PS5`),
links and signs it with the kit's native-app tooling (`ps5/package.sh`) and writes a zip with
an FTP upload script (`ps5/deliver/`).

## On the console

- App: `/data/homebrew/PPSA99030`
- Data: `/data/supermodel/` (`ROMs/`, `Config/Supermodel.ini`, `NVRAM/`, `Log/console.txt`)
- Optional `/data/supermodel/args.txt` holds command-line arguments.
