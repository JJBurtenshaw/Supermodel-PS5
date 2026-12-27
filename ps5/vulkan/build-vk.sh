#!/usr/bin/env bash
# Supermodel PS5 (Vulkan): builds a title that links RADV, Mihawk-99's PS5 port
# of Mesa's AMD Vulkan driver, with the toolchain of a StubStation-PS5 checkout
# (JJBurtenshaw/StubStation-PS5): its payload SDK v0.42 and SDK platform layer,
# its RADV release (tools/fetch-radv.sh), PacBrew's SDL2 (input and sound), the
# native-app tooling (ps5-native-tool, app_crt, libc.prx) and tooling/radv's
# link recipe. Linked as StubStation's tools/build.sh does with APP_VULKAN=1
# and as tattoohanz/Supermodel-PS5's ps5/build-title.sh does.
#
# Usage: ps5/vulkan/build-vk.sh <StubStation checkout> [VERSION] [TARGET]
#   TARGET: emulator (default): Supermodel, packages in ps5/vulkan/packages.txt
#           bringup: the bring-up test (VkBringUp.cpp), packages-bringup.txt
#   In the StubStation checkout, once:
#     bash tools/setup-native-dependencies.sh
#     bash tools/fetch-radv.sh              (needs gh, or the two .tar.zst in
#                                            .deps/native/radv-download/<tag>/)
#     bash tools/setup-pacbrew-dependencies.sh --resolve sdl2
#     bash tools/build-host-tools.sh && bash tools/rebuild-libc.sh
#   On the build machine: clang-18, lld-18, llvm-18 tools, libclang-rt-18-dev,
#   ninja, python3, zstd.
# Output: build-vk/<target>/delivery/Supermodel-PS5-v<VERSION>.zip (one
# folder per package).
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
station=$(cd "${1:?StubStation checkout}" && pwd)
version=${2:-dev}
target=${3:-emulator}
case $target in emulator|bringup) ;; *) echo "TARGET is emulator or bringup" >&2; exit 2;; esac
sdk=$station/.deps/native/ps5-payload-sdk
radv=$station/.deps/native/radv-release
pacbrew=$station/.deps/pacbrew/v0.40.2/sysroot/user/homebrew
zlib_include=$station/.deps/native/zlib/root/usr/include
tool=$station/build/host/ps5-native-tool
native=$station/tooling/native
clang=$(command -v "${PS5_CLANG:-clang-18}")
out=$repo/build-vk/$target
obj=$out/obj
gen=$out/gen
mkdir -p "$obj" "$gen" "$out/stubs"

for f in "$sdk/bin/prospero-lld" "$sdk/target/lib/libps5platform.a" "$radv/lib/libvulkan_radeon.ps5.a" \
    "$radv/include/vulkan/vulkan_core.h" "$pacbrew/lib/libSDL2.a" "$tool" "$station/runtime/libc.prx" \
    "$station/tooling/radv/radv-link.sh" "$zlib_include/zlib.h"; do
  [[ -e $f ]] || { echo "missing $f (see the usage at the top of this script)" >&2; exit 2; }
done
command -v ninja > /dev/null || { echo "ninja was not found" >&2; exit 2; }

cc() { PS5_PAYLOAD_SDK="$sdk" PS5_CLANG="$clang" sh "$station/tooling/prospero-clang18" "$@"; }

# ------------------------------------------------------------------ sources
if [[ $target == bringup ]]; then
  sources=(ps5/vulkan/VkPresenterStandalone.cpp ps5/vulkan/VkBringUp.cpp Src/OSD/PS5/Vulkan/PS5VkShims.c)
  packages=$repo/ps5/vulkan/packages-bringup.txt
else
  mapfile -t sources < <(grep -v '^\s*#' "$repo/ps5/vulkan/sources.txt" | sed '/^\s*$/d')
  sources+=(Src/OSD/PS5/Vulkan/VkPresenter.cpp Src/OSD/PS5/Vulkan/PS5VkShims.c Src/OSD/PS5/Vulkan/Display.cpp Src/Pkgs/volk_impl.cpp \
    Src/Graphics/Vulkan3D/VulkanContext.cpp Src/Graphics/Vulkan3D/VulkanMemory.cpp Src/Graphics/Vulkan3D/VulkanRingBuffer.cpp \
    Src/Graphics/Vulkan3D/VulkanTextureCache.cpp Src/Graphics/Vulkan3D/R3DSceneBuilder.cpp Src/Graphics/Vulkan3D/Vulkan2D.cpp \
    Src/Graphics/Vulkan3D/Vulkan3D.cpp Src/Graphics/Vulkan/VkModel1Render.cpp Src/OSD/PS5/Station/StationHost.cpp Src/OSD/PS5/PS5Gyro.cpp Src/OSD/PS5/PS5Wheel.cpp Src/OSD/PS5/PS5WheelUsb.c)
  packages=$repo/ps5/vulkan/packages.txt
  # The 68K core's opcode tables, made by Musashi's generator on this machine.
  musashi=$repo/Src/CPU/68K/Musashi
  if [[ ! -f $gen/m68kops.c || $gen/m68kops.c -ot $musashi/m68k_in.c ]]; then
    "${HOST_CC:-/usr/bin/cc}" -O2 -w "$musashi/m68kmake.c" -o "$gen/m68kmake"
    "$gen/m68kmake" "$gen" "$musashi/m68k_in.c" > /dev/null
  fi
  sources+=(Src/CPU/68K/Musashi/m68kcpu.c "$gen/m68kops.c" "$gen/m68kopac.c" "$gen/m68kopdm.c" "$gen/m68kopnz.c")
fi
# RADV's WSI waits pass monotonic deadlines to C11's realtime wait: StubStation's
# fix (tools/fix-radv-sync.sh renames the call in two members to this one).
sources+=("$station/src/platform/vk/radv_sync.c")

# ------------------------------------------------------------------ the compile, as a ninja file
defines="-DSUPERMODEL_PS5 -DSUPERMODEL_PS5_VULKAN -DSUPERMODEL_PS5_MENU -DSUPERMODEL_NO_LEGACY3D -D_REENTRANT \
-DSDL_MAIN_HANDLED -DGLEW_STATIC -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES -DSwanStationPS5_VULKAN \
'-DSUPERMODEL_VK_VERSION=\"$version\"'"
python3 -I - "$repo" "$gen" "$obj" "$out/build.ninja" "$station/tooling/prospero-clang18" "$sdk" "$clang" \
    "$radv/include" "$pacbrew/include" "$zlib_include" "$defines" "${sources[@]}" <<'PY'
import os, sys
repo, gen, obj, ninja_path, wrapper, sdk, clang, radv_inc, pacbrew_inc, zlib_inc, defines = sys.argv[1:12]
sources = sys.argv[12:]
# The Vulkan shim's GL types first (Src/OSD/PS5/Vulkan/shim/GL/glew.h), then
# every source's directory, as Makefiles/Rules.inc's INCLUDE_DIRS.
dirs = ["Src/OSD/PS5/Vulkan/shim", "Src", "Src/OSD/PS5/Vulkan"]
for f in sources:
    if os.path.isabs(f):
        continue
    d = os.path.dirname(f)
    if d not in dirs:
        dirs.append(d)
inc = " ".join("-I" + os.path.join(repo, d) for d in dirs)
inc += f" -I{gen} -isystem {radv_inc} -isystem {pacbrew_inc}/SDL2 -isystem {pacbrew_inc} -idirafter {zlib_inc}"
common = f"-O2 -march=znver2 -ffunction-sections -fdata-sections {defines} {inc}"
lines = [
    f"cc = env PS5_PAYLOAD_SDK={sdk} PS5_CLANG={clang} sh {wrapper}",
    f"cxxflags = -std=c++17 -frtti -fexceptions -fcxx-exceptions -Wall -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function -Wno-unused-private-field -Wno-deprecated-declarations {common}",
    f"cflags = -std=gnu11 -w {common}",
    "musashiflags = '-DINLINE=static inline' -I" + os.path.join(repo, "Src/CPU/68K/Musashi"),
    "rule cxx",
    "  command = $cc $cxxflags $extra -MD -MF $out.d -c $in -o $out",
    "  depfile = $out.d",
    "  deps = gcc",
    "  description = CXX $in",
    "rule cc",
    "  command = $cc $cflags $extra -MD -MF $out.d -c $in -o $out",
    "  depfile = $out.d",
    "  deps = gcc",
    "  description = CC $in",
]
objects, seen = [], set()
for f in sources:
    path = f if os.path.isabs(f) else os.path.join(repo, f)
    o = os.path.join(obj, os.path.splitext(os.path.basename(path))[0] + ".o")
    if o in seen:
        sys.exit(f"two sources make {o}")
    seen.add(o)
    objects.append(o)
    if path.endswith(".c"):
        lines.append(f"build {o}: cc {path}")
        if "m68k" in os.path.basename(path):
            lines.append("  extra = $musashiflags")
    else:
        lines.append(f"build {o}: cxx {path}")
        if path.endswith("Src/OSD/SDL/Main.cpp"):
            lines.append("  extra = -Dmain=SupermodelMain")   # Src/OSD/PS5/PS5Main.cpp is main()
lines.append("build all: phony " + " ".join(objects))
lines.append("default all")
text = "\n".join(lines) + "\n"
open(ninja_path + ".objects", "w").write("\n".join(objects) + "\n")
try:
    if open(ninja_path).read() == text:
        sys.exit(0)
except FileNotFoundError:
    pass
open(ninja_path, "w").write(text)
PY
if ! ninja -C "$out" > "$out/ninja.log" 2>&1; then
  grep -E "error:|FAILED" -A4 "$out/ninja.log" | head -60 >&2
  echo "build-vk.sh: compiling failed, the whole log is $out/ninja.log" >&2
  exit 1
fi
mapfile -t objects < "$out/build.ninja.objects"
# StubStation's shelf ("Launch SS", Src/OSD/PS5/Station/): the checkout's interface as one object, every symbol of it
# local but station_embedded_run (its tools/build-embedded.sh, on its supermodel-embed branch).
if [[ $target == emulator ]]; then
  STATION_HOST_VERSION="$version" bash "$station/tools/build-embedded.sh"   # the shelf shows this version
  objects+=("$station/build/embedded/station.o")
fi
for name in app_crt app_cpp_runtime; do
  cc -std=c++20 -O2 -fno-exceptions -fno-rtti -c "$native/$name.cpp" -o "$obj/$name.o"
done

# ------------------------------------------------------------------ link
# The driver, with StubStation's clock fix.
bash "$station/tools/fix-radv-sync.sh"
archive=$station/build/radv-sync/libvulkan_radeon.ps5.a

# AGC lives in system modules the SDK has no stubs for: link-only libraries.
stub_options=()
stub_libs=()
for library in libSceAgc:agc_link_stub libSceAgcDriver:agc_driver_link_stub; do
  name=${library%%:*} src=${library#*:}
  cc -std=c11 -O2 -fPIC -c "$station/tooling/ps5-stubs/$src.c" -o "$out/stubs/$src.o"
  "$sdk/bin/prospero-lld" --shared -soname "$name.prx" -o "$out/stubs/$name.so" "$out/stubs/$src.o"
  stub_libs+=("$out/stubs/$name.so")
  stub_options+=(--stub "$out/stubs/$name.so")
done

# shellcheck source=/dev/null
source "$station/tooling/radv/radv-link.sh"
PS5_CLANG="$clang" LLVM_NM="$(command -v llvm-nm-18 || command -v llvm-nm)" \
  radv_link_recipe "$station" "$sdk" "$archive"
# The real IDs for the effective ones (Mesa's disk cache: PS5VkShims.c).
radv_link_flags+=(--wrap=geteuid --wrap=getegid --wrap=fprintf)

# PacBrew's SDL2 (pkg-config's list for sdl2, less the keyboard and IME
# modules, which stop a title from launching: PS5VkShims.c), SDL2_net and
# libnfs; no zlib: RADV's archive carries its own.
libs=("$pacbrew/lib/libSDL2.a" "$pacbrew/lib/libiconv.a" "$pacbrew/lib/libsamplerate.a"
  -lSceSystemService -lSceUserService -lScePad -lSceAudioOut -lSceVideoOut)
[[ $target == emulator ]] && libs+=("$pacbrew/lib/libSDL2_net.a" "$pacbrew/lib/libnfs.a")

echo "LINK llvm-pie.elf ($(du -m "$archive" | cut -f1) MB driver)"
rm -f "$out/llvm-pie.elf"
"$sdk/bin/prospero-lld" "${radv_linker_script[@]}" --error-limit=0 --eh-frame-hdr --no-dynamic-linker \
  -z nodynamic-undefined-weak "${radv_link_flags[@]}" \
  --version-script "$native/app-symbols.map" --exclude-libs=ALL \
  -e _start -o "$out/llvm-pie.elf" \
  "$obj/app_crt.o" "$obj/app_cpp_runtime.o" \
  --start-group "${objects[@]}" "${libs[@]}" --end-group \
  "${stub_libs[@]}" "${radv_link_inputs[@]}" \
  -L "$sdk/target/lib" --as-needed "$sdk"/target/lib/*.so 2>&1 | grep -v 'unknown -z value' || true
[[ -f $out/llvm-pie.elf ]] || { echo "build-vk.sh: link failed" >&2; exit 1; }
"$tool" link --in "$out/llvm-pie.elf" --out "$out/eboot.elf" --stub-dir "$sdk/target/lib" "${stub_options[@]}" \
  --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf

# statfs (libkernel_sys's) crashed the shelf as it opened (vk64): fail a build that calls it again.
if llvm-nm-18 -u "$out/llvm-pie.elf" | awk '{print $2}' | grep -qx statfs; then
  echo "build-vk.sh: the app calls statfs, which crashed the shelf at startup on the PS5" >&2
  exit 1
fi

# Modules that stop a title from launching (StubStation's tools/check-imports.py).
python3 -I "$station/tools/check-imports.py" "$out/eboot.elf"

# ------------------------------------------------------------------ app folders, one per package
dist=$out/dist
rm -rf "$dist"
mkdir -p "$dist"
while read -r title attribute3 name; do
  [[ -z $title || $title == \#* ]] && continue
  app=$dist/$title
  mkdir -p "$app/sce_sys" "$app/sce_module"
  "$tool" self --sign --in "$out/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
  python3 -I - "$repo/ps5/vulkan/param.json" "$app/sce_sys/param.json" "$title" "$attribute3" "$name" "$version" <<'PY'
import json, re, sys
src, dst, title, attribute3, name, version = sys.argv[1:7]
p = json.load(open(src))
# the version the console shows (and an update is compared by): X.Y.Z as XX.YYY.ZZZ, 1.2.0 -> 01.002.000
m = re.match(r"(\d+)\.(\d+)\.(\d+)", version)
if m:
    p["contentVersion"] = "%02d.%03d.%03d" % tuple(int(x) for x in m.groups())
p["titleId"] = title
p["conceptId"] = title[4:]
p["contentId"] = f"IV0000-{title}_00-SUPERMODELVK0000"
p["attribute3"] = int(attribute3)
p["localizedParameters"][p["localizedParameters"]["defaultLanguage"]]["titleName"] = name
json.dump(p, open(dst, "w"), indent=2)
open(dst, "a").write("\n")
PY
  cp "$repo/ps5/sce_sys/icon0.png" "$app/sce_sys/icon0.png"
  # the home screen's background (pic0) and the launch screen (pic1): 3840x2160 BC7 DDS
  for pic in pic0.dds pic1.dds; do
    [[ -f $repo/ps5/sce_sys/$pic ]] && cp "$repo/ps5/sce_sys/$pic" "$app/sce_sys/$pic"
  done
  cp "$station/runtime/libc.prx" "$app/sce_module/libc.prx"
  # The Lapy helper for this title (StubStation's tools/build-lapy-helper.py), which the shelf's unlock asks for
  # when no HEN answers: without the unlock the sandbox hides the drives' space (About > Drives) and the USB drives.
  if [[ $target == emulator ]]; then
    helper="$out/lapy-helper/$title"
    python3 "$station/tools/build-lapy-helper.py" "$title" "$helper"
    cp "$helper/lapy.elf" "$helper/lapy-manifest.json" "$app/"
    mkdir -p "$app/licenses"
    cp "$helper/Lapy-MIT.txt" "$app/licenses/Lapy-MIT.txt"
  fi
  # Every import's GOT slot, for the title to report those the console leaves
  # empty. The first line places a marker variable, from which the title finds
  # where it was loaded.
  { llvm-nm-18 "$out/llvm-pie.elf" | awk '$3 == "supermodel_import_marker" { print $1, "@marker" }'
    llvm-readelf-18 -r --wide "$out/llvm-pie.elf" |
      awk '$3 == "R_X86_64_GLOB_DAT" || $3 == "R_X86_64_JUMP_SLOT" { print $1, $5 }'; } > "$app/imports.txt"
  "$tool" self --inspect --file "$app/eboot.bin" > /dev/null
  mkdir -p "$app/licenses"
  cp "$repo/Docs/LICENSE.txt" "$app/licenses/LICENSE-Supermodel.txt"
  if [[ $target == emulator ]]; then
    # Files Supermodel copies to /data/supermodel on first launch (as ps5/package.sh).
    mkdir -p "$app/assets/Config" "$app/assets/Assets"
    cp "$repo/Config/Games.xml" "$repo/Config/Music.xml" "$app/assets/Config/"
    [[ -f $repo/ps5/Supermodel.ini ]] && cp "$repo/ps5/Supermodel.ini" "$app/assets/Config/"
    cp "$repo/Assets/p1crosshair.bmp" "$repo/Assets/p2crosshair.bmp" "$app/assets/Assets/"
    cp "$repo/Docs/LICENSE.txt" "$app/assets/LICENSE.txt"
    # StubStation's interface files (fonts, case art, sounds) for "Launch SS"
    cp -r "$station/build/embedded/assets" "$app/assets/station"
    # the wide Supermodel logo (Jonathan's), for the shelf's opening splash
    cp "$repo/ps5/sce_sys/logo.png" "$app/assets/station/logo.png"
    cp "$repo/ps5/sce_sys/splash_bg.jpg" "$app/assets/station/splash_bg.jpg"
    # the Model 3 theme's wallpaper (ps5/tools/make-shelf-wallpaper.py) and font (Kanit, SIL Open Font License)
    cp "$repo/ps5/sce_sys/shelf_bg.jpg" "$app/assets/station/shelf_bg.jpg"
    cp "$repo"/ps5/assets/fonts/* "$app/assets/station/fonts/"
    cp "$station/LICENSE" "$app/licenses/LICENSE-StubStation.txt"
    cp "$station/systems/stub/THIRD-PARTY.txt" "$app/licenses/THIRD-PARTY-StubStation.txt"
    echo "$version (Vulkan)" > "$app/assets/ps5-version.txt"
  fi
  echo "$version" > "$app/version.txt"
  # A readable copy of param.json and the title ID: RADV reads attribute3 for
  # the 120 Hz mode (PS5_VIDEOOUT_PARAM_JSON), and /app0/sce_sys may be hidden.
  mkdir -p "$app/assets"
  cp "$app/sce_sys/param.json" "$app/assets/param.json"
  echo "$title" > "$app/assets/title-id.txt"
done < "$packages"
# The linked ELF, kept per version so crash reports (offsets from PS5Crumb)
# can be turned into function names: llvm-symbolizer-18 --obe=<elf> <address>.
mkdir -p "$out/symbols"
cp "$out/llvm-pie.elf" "$out/symbols/supermodel-vk-$version.elf"

mkdir -p "$out/delivery"
zip=$out/delivery/Supermodel-PS5-v$version.zip # named as the Station apps' release zips
rm -f "$zip"
(cd "$dist" && python3 -I -m zipfile -c "$zip" */)
(cd "$out/delivery" && sha256sum "$(basename "$zip")" > "$(basename "$zip").sha256")
echo "Built $zip ($(stat -c %s "$zip") bytes)"
