#!/usr/bin/env bash
# Supermodel PS5 (Vulkan): builds a title that links RADV, Mihawk-99's PS5 port
# of Mesa's AMD Vulkan driver, with the toolchain of a StubStation-PS5 checkout
# (JJBurtenshaw/StubStation-PS5): its payload SDK v0.42 and SDK platform layer,
# its RADV release (tools/fetch-radv.sh), PacBrew's SDL2 (input and sound), the
# native-app tooling (ps5-native-tool, app_crt, libc.prx) and tooling/radv's
# link recipe. Linked as StubStation's tools/build.sh does with APP_VULKAN=1
# and as tattoohanz/Supermodel-PS5's ps5/build-title.sh does.
#
# Usage: ps5/vulkan/build-vk.sh <StubStation checkout> [VERSION]
#   In the StubStation checkout, once:
#     bash tools/setup-native-dependencies.sh
#     bash tools/fetch-radv.sh              (needs gh, or the two .tar.zst in
#                                            .deps/native/radv-download/<tag>/)
#     bash tools/setup-pacbrew-dependencies.sh --resolve sdl2
#     bash tools/build-host-tools.sh && bash tools/rebuild-libc.sh
# Output: build-vk/delivery/supermodel-ps5-vk-<VERSION>.zip, holding one folder
# for each package in ps5/vulkan/packages.txt.
#
# The first target is the bring-up test (ps5/vulkan/VkBringUp.cpp); the
# emulator follows on the same recipe.
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
station=$(cd "${1:?StubStation checkout}" && pwd)
version=${2:-dev}
sdk=$station/.deps/native/ps5-payload-sdk
radv=$station/.deps/native/radv-release
pacbrew=$station/.deps/pacbrew/v0.40.2/sysroot/user/homebrew
tool=$station/build/host/ps5-native-tool
native=$station/tooling/native
clang=$(command -v "${PS5_CLANG:-clang-18}")
out=$repo/build-vk
obj=$out/obj
mkdir -p "$obj" "$out/stubs"

for f in "$sdk/bin/prospero-lld" "$sdk/target/lib/libps5platform.a" "$radv/lib/libvulkan_radeon.ps5.a" \
    "$radv/include/vulkan/vulkan_core.h" "$pacbrew/lib/libSDL2.a" "$tool" "$station/runtime/libc.prx" \
    "$station/tooling/radv/radv-link.sh"; do
  [[ -e $f ]] || { echo "missing $f (see the usage at the top of this script)" >&2; exit 2; }
done

cc() { PS5_PAYLOAD_SDK="$sdk" PS5_CLANG="$clang" sh "$station/tooling/prospero-clang18" "$@"; }

defines=(-DSUPERMODEL_PS5 -DSUPERMODEL_PS5_VULKAN "-DSUPERMODEL_VK_VERSION=\"$version\"" -D_REENTRANT)
includes=(-I"$repo/Src" -I"$repo/Src/OSD/PS5/Vulkan" -isystem "$radv/include" -isystem "$pacbrew/include/SDL2"
  -isystem "$pacbrew/include")
cxxflags=(-std=c++17 -O2 -march=znver2 -Wall -Wno-unused-function -ffunction-sections -fdata-sections
  -fexceptions -fcxx-exceptions "${defines[@]}" "${includes[@]}")

sources=(
  "$repo/Src/OSD/PS5/Vulkan/VkPresenter.cpp"
  "$repo/ps5/vulkan/VkBringUp.cpp"
)
objects=()
for src in "${sources[@]}"; do
  o=$obj/$(basename "${src%.*}").o
  echo "CXX $(realpath --relative-to="$repo" "$src")"
  cc "${cxxflags[@]}" -c "$src" -o "$o"
  objects+=("$o")
done
# RADV's WSI waits pass monotonic deadlines to C11's realtime wait: StubStation's
# fix (tools/fix-radv-sync.sh renames the call in two members to this one).
cc -std=c11 -O2 -DSwanStationPS5_VULKAN -c "$station/src/platform/vk/radv_sync.c" -o "$obj/radv_sync.o"
cc -std=c11 -O2 -c "$repo/Src/OSD/PS5/Vulkan/PS5VkShims.c" -o "$obj/PS5VkShims.o"
objects+=("$obj/radv_sync.o" "$obj/PS5VkShims.o")
for name in app_crt app_cpp_runtime; do
  cc -std=c++20 -O2 -fno-exceptions -fno-rtti -c "$native/$name.cpp" -o "$obj/$name.o"
done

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
# The real IDs for the effective ones (Mesa's disk cache: VkBringUp.cpp).
radv_link_flags+=(--wrap=geteuid --wrap=getegid)

# PacBrew's SDL2 and what it needs (pkg-config's list for sdl2), without zlib:
# RADV's archive carries its own.
sdl_libs=("$pacbrew/lib/libSDL2.a" "$pacbrew/lib/libiconv.a" "$pacbrew/lib/libsamplerate.a"
  -lSceSystemService -lSceUserService -lScePad -lSceAudioOut -lSceVideoOut)

echo "LINK llvm-pie.elf ($(du -m "$archive" | cut -f1) MB driver)"
"$sdk/bin/prospero-lld" "${radv_linker_script[@]}" --error-limit=0 --eh-frame-hdr --no-dynamic-linker \
  -z nodynamic-undefined-weak "${radv_link_flags[@]}" \
  --version-script "$native/app-symbols.map" --exclude-libs=ALL \
  -e _start -o "$out/llvm-pie.elf" \
  "$obj/app_crt.o" "$obj/app_cpp_runtime.o" \
  --start-group "${objects[@]}" "${sdl_libs[@]}" --end-group \
  "${stub_libs[@]}" "${radv_link_inputs[@]}" \
  -L "$sdk/target/lib" --as-needed "$sdk"/target/lib/*.so
"$tool" link --in "$out/llvm-pie.elf" --out "$out/eboot.elf" --stub-dir "$sdk/target/lib" "${stub_options[@]}" \
  --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf

# Modules that stop a title from launching (StubStation's tools/check-imports.py).
python3 -I "$station/tools/check-imports.py" "$out/eboot.elf"

# One app folder per package (title ID, attribute3, name).
dist=$out/dist
rm -rf "$dist"
mkdir -p "$dist"
while read -r title attribute3 name; do
  [[ -z $title || $title == \#* ]] && continue
  app=$dist/$title
  mkdir -p "$app/sce_sys" "$app/sce_module"
  "$tool" self --sign --in "$out/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
  python3 - "$repo/ps5/vulkan/param.json" "$app/sce_sys/param.json" "$title" "$attribute3" "$name $version" <<'PY'
import json, sys
src, dst, title, attribute3, name = sys.argv[1:6]
p = json.load(open(src))
p["titleId"] = title
p["conceptId"] = title[4:]
p["contentId"] = f"IV0000-{title}_00-SUPERMODELVK0000"
p["attribute3"] = int(attribute3)
p["localizedParameters"][p["localizedParameters"]["defaultLanguage"]]["titleName"] = name
json.dump(p, open(dst, "w"), indent=2)
open(dst, "a").write("\n")
PY
  cp "$repo/ps5/sce_sys/icon0.png" "$app/sce_sys/icon0.png"
  cp "$station/runtime/libc.prx" "$app/sce_module/libc.prx"
  # Every import's GOT slot: the title reports those the console leaves empty.
  # The first line places a marker variable, from which the title finds where
  # it was loaded.
  { llvm-nm-18 "$out/llvm-pie.elf" | awk '$3 == "supermodel_import_marker" { print $1, "@marker" }'
    llvm-readelf-18 -r --wide "$out/llvm-pie.elf" |
      awk '$3 == "R_X86_64_GLOB_DAT" || $3 == "R_X86_64_JUMP_SLOT" { print $1, $5 }'; } > "$app/imports.txt"
  "$tool" self --inspect --file "$app/eboot.bin" > /dev/null
  mkdir -p "$app/licenses"
  cp "$repo/Docs/LICENSE.txt" "$app/licenses/LICENSE-Supermodel.txt"
  echo "$version" > "$app/version.txt"
done < "$repo/ps5/vulkan/packages.txt"

mkdir -p "$out/delivery"
zip=$out/delivery/supermodel-ps5-vk-$version.zip
rm -f "$zip"
(cd "$dist" && python3 -m zipfile -c "$zip" */)
sha256sum "$zip" | sed "s#  .*/#  #" > "$zip.sha256"
echo "Built $zip ($(stat -c %s "$zip") bytes)"
