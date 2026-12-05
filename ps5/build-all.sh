#!/usr/bin/env bash
# Rebuild Supermodel for PS5 from scratch on Linux/WSL (Ubuntu 24.04).
#
# Usage: ps5/build-all.sh <starter kit checkout> <ps5-opengl-gl46 SDK dir> [VERSION]
#   - The kit must have run "make deps".
#   - The SDK comes from this repo's "PS5 OpenGL SDK" GitHub release
#     (ps5-opengl-sdk-<commit>.tar.gz; verify its .sha256, extract it).
#     Builds from 0.1.16 on use ps5-opengl-sdk-<commit>-async (the driver with
#     ps5/patches/ps5-opengl-async.patch; run the workflow with variant=async).
#     From 0.1.19 on: ps5-opengl-sdk-<commit>-fast (variant=fast: async plus
#     ps5/patches/ps5-opengl-fast-tiling.patch). From 0.1.20 on: -vrr (fast with
#     runtime display modes, for 120 Hz/VRR output).
# Output: build-ps5/delivery/supermodel-ps5-<VERSION>.zip
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
KIT=$(cd "${1:?kit path}" && pwd)
SDK=$(cd "${2:?SDK path}" && pwd)
VERSION=${3:-dev}
DRIVER_REF=6b6bb2039f741287ed7f1bc6bc4b2c589709a0ba   # darkxex/ps5-opengl v1.0.2
SDL_REF=8c56053f13ca13a0c050de613706ff69eb615836      # ps5-payload-dev/SDL, pinned by the driver
work="$repo/build-ps5/work"
mkdir -p "$work"

fetch() { # url dir ref
  [[ -d $2/.git ]] || git clone -q "$1" "$2"
  git -C "$2" fetch -q --depth 1 origin "$3" 2>/dev/null || git -C "$2" fetch -q origin
  git -C "$2" checkout -q "$3"
}
fetch https://github.com/darkxex/ps5-opengl.git "$work/ps5-opengl" "$DRIVER_REF"
fetch https://github.com/ps5-payload-dev/SDL.git "$work/SDL" "$SDL_REF"

# Local bridge changes: enable SDL audio (PS5 sceAudioOut driver) and clearer window errors.
patch="$repo/ps5/patches/ps5-opengl-sdl2-bridge.patch"
git -C "$work/ps5-opengl" checkout -q -- integration
git -C "$work/ps5-opengl" apply "$patch"
patch_sum=$(sha256sum "$patch" | cut -d' ' -f1)

# SDL2 bridge (SDL with the driver's EGL/OpenGL video backend).
sdl_out="$work/ps5-opengl/build/sdl-native"
if [[ ! -f $sdl_out/sdk/lib/libSDL2.a || "$(cat "$sdl_out/.patch-sum" 2>/dev/null)" != "$patch_sum" ]]; then
  rm -rf "$sdl_out"
  python3 "$work/ps5-opengl/integration/SDL2/build.py" native --sdl-source "$work/SDL" \
    --sdk-prefix "$SDK" --out "$sdl_out" \
    --payload-sdk "$KIT/.deps/native/ps5-payload-sdk" --compiler-wrapper "$KIT/tooling/prospero-clang18"
  echo "$patch_sum" > "$sdl_out/.patch-sum"
fi

make -C "$repo" -f Makefiles/Makefile.PS5 -j"$(nproc)" \
  PS5_PAYLOAD_SDK="$KIT/.deps/native/ps5-payload-sdk" \
  PACBREW_SYSROOT="$KIT/.deps/pacbrew/v0.40.2/sysroot" \
  PS5_OPENGL_PREFIX="$SDK" SDL2_INCLUDE="$sdl_out/sdk/include/SDL2"

KIT="$KIT" DRIVER="$work/ps5-opengl" PS5_OPENGL_PREFIX="$SDK" \
SDL2_LIB="$sdl_out/sdk/lib/libSDL2.a" VERSION="$VERSION" bash "$repo/ps5/package.sh"

bash "$repo/ps5/deliver/make-delivery.sh" "$repo/build-ps5/app/dist/${TITLE_ID:-PPSA99030}" \
  "supermodel-ps5-$VERSION" "$repo/build-ps5/delivery"
