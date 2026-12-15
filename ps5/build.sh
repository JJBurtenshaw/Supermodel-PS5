#!/usr/bin/env bash
# Builds Supermodel for PS5's release zip, the version in ps5/VERSION, the way StubStation-PS5's tools/station/build.sh
# builds the Station apps: dist/Supermodel-PS5-v<version>.zip, with its .sha256. Then ps5/release.sh publishes it.
#
#   ps5/build.sh                     # with the StubStation-PS5 checkout beside this one (../StubStation-PS5)
#   ps5/build.sh ~/release/StubStation
#   RC=1 ps5/build.sh                # a release candidate: 1.0.0-rc1, to try on the console
#   BETA=1 ps5/build.sh              # a beta the same way: 1.0.0-beta1
#
# The shelf is compiled from the StubStation checkout as it is (its main branch: git pull there first). Its
# dependencies (the payload SDK, RADV, PacBrew's ports, the host tools, libc.prx) are fetched and built there the first
# time; RADV comes from JJBurtenshaw/Station-deps, so gh must be signed in (gh auth login).
# Needs (Ubuntu 24.04 or WSL): clang-18, lld-18, llvm-18, libclang-rt-18-dev, ninja-build, ccache, python3, zstd, gh.
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
station=${1:-${STATION:-$(dirname "$repo")/StubStation-PS5}}
die() { printf '\n\033[31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }
step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }

[[ -d $station/tools && -f $station/tools/build-embedded.sh ]] ||
  die "no StubStation-PS5 checkout at $station: give its folder (ps5/build.sh <folder>), or clone it there"
station=$(cd "$station" && pwd)
version=$(tr -d '[:space:]' < "$repo/ps5/VERSION")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "ps5/VERSION isn't X.Y.Z: $version"
[[ -z ${RC:-} ]] || version+="-rc$RC"
[[ -z ${BETA:-} ]] || version+="-beta$BETA"

step "Supermodel $version, with the shelf from $station ($(git -C "$station" log -1 --format='%h %s' 2>/dev/null | cut -c1-80))"

# StubStation's dependencies, once (each step does nothing when it's already done)
if [[ ! -f $station/.deps/native/radv-release/.tag || ! -f $station/build/host/ps5-native-tool ||
      ! -f $station/runtime/libc.prx || ! -d $station/third_party/rcheevos/include ]]; then
  step "StubStation's dependencies"
  git -C "$station" submodule update --init --recursive --depth=1 third_party/rcheevos
  git -C "$station" submodule update --init --depth=1 third_party/swanstation
  bash "$station/tools/setup-native-dependencies.sh"
  bash "$station/tools/fetch-radv.sh"
  bash "$station/tools/setup-pacbrew-dependencies.sh" --resolve sdl2 libcurl > /dev/null
  bash "$station/tools/build-host-tools.sh"
  bash "$station/tools/rebuild-libc.sh"
fi

step "Build"
bash "$repo/ps5/vulkan/build-vk.sh" "$station" "$version"

name=Supermodel-PS5-v$version.zip
mkdir -p "$repo/dist"
cp "$repo/build-vk/emulator/delivery/$name" "$repo/build-vk/emulator/delivery/$name.sha256" "$repo/dist/"
printf '\n\033[1mRelease zip:\033[0m %s\n' "$repo/dist/$name"
