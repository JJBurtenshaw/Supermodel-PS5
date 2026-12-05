#!/usr/bin/env bash
# Link Supermodel for PS5 and assemble the native folder app.
#
# Follows the PS5 OpenGL SDL2 integration recipe (integration/SDL2/folder.py in
# ps5-opengl): the starter kit's native-app tooling links and signs, the driver
# supplies app_heap.c/runtime_shims.c, its linker script and its malloc wrap set.
#
# Usage: ps5/package.sh
# Environment:
#   KIT                PS5 Native SDL2 Starter checkout, after "make deps"
#   DRIVER             ps5-opengl source checkout (for native-app/ files)
#   PS5_OPENGL_PREFIX  installed OpenGL 4.6 SDK (ps5-opengl-gl46/)
#   SDL2_LIB           libSDL2.a built with the driver's SDL2 bridge
#   TITLE_ID           default PPSA99030
#   VERSION            default 0.1.0 (goes into the title name and delivery zip)
#   LINK_LIBC_A        1 (default) links the SDK's static libc.a like the kit; 0 leaves it out
set -Eeuo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
: "${KIT:?set KIT}" "${DRIVER:?set DRIVER}" "${PS5_OPENGL_PREFIX:?set PS5_OPENGL_PREFIX}" "${SDL2_LIB:?set SDL2_LIB}"
TITLE_ID=${TITLE_ID:-PPSA99030}
VERSION=${VERSION:-0.1.0}
KIT=$(cd "$KIT" && pwd); DRIVER=$(cd "$DRIVER" && pwd)
PS5_OPENGL_PREFIX=$(cd "$PS5_OPENGL_PREFIX" && pwd)
SDL2_LIB=$(realpath -e "$SDL2_LIB")
lib="$repo/bin-ps5/libsupermodel-ps5.a"; main_obj="$repo/bin-ps5/PS5Main.o"
for f in "$lib" "$main_obj" "$KIT/runtime/libc.prx" "$DRIVER/native-app/app_heap.c"; do
  [[ -f $f ]] || { echo "missing: $f" >&2; exit 2; }
done
(cd "$PS5_OPENGL_PREFIX" && sha256sum --check --strict --quiet manifest.sha256)

stage="$repo/build-ps5/app"
rm -rf -- "$stage"; mkdir -p "$stage/.deps"
# Private copy of the kit's tooling: build.sh and the module writer are patched below.
tar -C "$KIT" --exclude=./.git --exclude=./.deps --exclude=./build --exclude=./dist \
    --exclude=./src --exclude=./sce_sys --exclude=./assets --exclude='__pycache__' -cf - . | tar -C "$stage" -xf -
cp -a "$KIT/.deps/native" "$stage/.deps/native"
cp -al "$KIT/.deps/pacbrew" "$stage/.deps/pacbrew" 2>/dev/null || cp -a "$KIT/.deps/pacbrew" "$stage/.deps/pacbrew"
sdk="$stage/.deps/native/ps5-payload-sdk"

replace_once() { # file old new
  python3 - "$@" <<'PY'
import sys
path, old, new = sys.argv[1:]
text = open(path).read()
if text.count(old) != 1:
    raise SystemExit(f"starter kit layout changed: {path}: {old!r}")
open(path, "w").write(text.replace(old, new))
PY
}
replace_once "$stage/tooling/native/sce_module_writer.cpp" \
  'write_u64(result.data, result.heap_size, std::numeric_limits<std::uint64_t>::max());' \
  'write_u64(result.data, result.heap_size, 0x10000000ULL);'
replace_once "$stage/tools/build.sh" '--eh-frame-hdr \' \
  '--eh-frame-hdr --wrap=malloc --wrap=calloc --wrap=realloc --wrap=free --wrap=posix_memalign --wrap=malloc_usable_size \'
# The payload SDK copy gains the driver's AGC import stubs below, so only the
# PacBrew tree keeps its pinned hash.
replace_once "$stage/tools/build.sh" '--require-cache --tree all' '--require-cache --tree pacbrew'
# LINK_LIBC_A=0 leaves the payload SDK's static libc.a out of the link (as the
# driver's own showcase does) so libc comes only from libSceLibcInternal.
if [[ ${LINK_LIBC_A:-1} == 0 ]]; then
  replace_once "$stage/tools/build.sh" '    "$sdk_root/target/lib/libc.a"
' ''
fi
# The payload SDK's libc.a is meant for payloads: many of its members (mmap,
# thr_*, ...) issue raw syscalls, which a native title may not make and which
# end in SYSTEM_ILLEGAL_FUNCTION_CALL. Put libkernel's stub ahead of the
# runtime archives so every kernel call it exports is imported from it. Only
# libkernel moves: other system stubs (libSceGLSlimVSH's EGL/GL,
# libSceLibcInternal's C++ runtime) must not shadow the static libraries.
replace_once "$stage/tools/build.sh" 'link_inputs+=(
    --start-group' 'link_inputs+=(
    "$sdk_root/target/lib/libkernel.so"
    --start-group'
cp "$stage/tooling/native/ps5-pie.ld" "$stage/tooling/native/ps5-pie-base.ld"
cp "$DRIVER/native-app/ps5-pie.ld" "$DRIVER/native-app/app-symbols.map" "$stage/tooling/native/"
for name in libSceAgc.so libSceAgcDriver.so; do
  [[ -f $PS5_OPENGL_PREFIX/lib/$name ]] && cp "$PS5_OPENGL_PREFIX/lib/$name" "$sdk/target/lib/$name"
done

mkdir -p "$stage/src" "$stage/vendor" "$stage/sce_sys" "$stage/assets"
cp "$DRIVER/native-app/app_heap.c" "$stage/src/"
cp "$repo/ps5/native/supermodel_shims.c" "$stage/src/"

# Presentation: our own icon and a title-specific param.json.
cp "$repo/ps5/sce_sys/icon0.png" "$stage/sce_sys/icon0.png"
python3 - "$DRIVER/native-app/param.json" "$stage/sce_sys/param.json" "$TITLE_ID" "$VERSION" <<'PY'
import json, sys
src, dst, title, version = sys.argv[1:]
p = json.load(open(src))
digits = title[4:]
p["titleId"] = title
p["conceptId"] = digits
p["contentId"] = f"UP9000-{title}_00-SUPERMODELPS5000"
lang = p["localizedParameters"]["defaultLanguage"]
p["localizedParameters"][lang]["titleName"] = f"Supermodel PS5 {version}"
json.dump(p, open(dst, "w"), indent=2)
open(dst, "a").write("\n")
PY
# 120 Hz output (VRR) needs the title to declare it; a driver SDK with runtime
# display modes can present at 120 Hz.
display_fps=60
[[ -f $PS5_OPENGL_PREFIX/include/ps5_opengl_display_modes.h ]] && display_fps=120
python3 "$DRIVER/tools/native-display-metadata.py" "$stage/sce_sys/param.json" --fps "$display_fps"
# VRR as retail titles declare it: 0x40 (120 Hz) with 0x40000 (VRR). The
# driver's 0x80000 asks for a 120 Hz mode that turns the console's VRR off.
python3 - "$stage/sce_sys/param.json" <<'PY'
import json, sys
path = sys.argv[1]
p = json.load(open(path))
a = p.get("attribute3", 0)
if a & 0x40:
    p["attribute3"] = (a & ~0x80000) | 0x40040
json.dump(p, open(path, "w"), indent=2)
open(path, "a").write("\n")
PY

# Files Supermodel copies to /data/supermodel on first launch.
mkdir -p "$stage/assets/Config" "$stage/assets/Assets"
cp "$repo/Config/Games.xml" "$repo/Config/Music.xml" "$stage/assets/Config/"
[[ -f $repo/ps5/Supermodel.ini ]] && cp "$repo/ps5/Supermodel.ini" "$stage/assets/Config/"
cp "$repo/Assets/p1crosshair.bmp" "$repo/Assets/p2crosshair.bmp" "$stage/assets/Assets/"
cp "$repo/Docs/LICENSE.txt" "$stage/assets/LICENSE.txt"
echo "$VERSION" > "$stage/assets/ps5-version.txt"   # shown on the main menu

# One linker-script "archive" carries every link input, as folder.py does.
hb="$KIT/.deps/pacbrew/v0.40.2/sysroot/user/homebrew/lib"
clang_rt=$(clang-18 --print-resource-dir)/lib/linux/libclang_rt.builtins-x86_64.a
gl_lib="$PS5_OPENGL_PREFIX/lib/libPS5OpenGL.a"
[[ -f $gl_lib ]] || gl_lib="$PS5_OPENGL_PREFIX/lib/libPS5OpenGLCore33.a"
inputs=("$main_obj" "$lib" "$SDL2_LIB" "$hb/libSDL2_net.a" "$hb/libnfs.a" "$hb/libz.a" "$hb/libiconv.a" "$gl_lib"
        "$sdk/target/lib/libunwind.a" "$sdk/target/lib/libc++abi.a" "$sdk/target/lib/libc++.a" "$clang_rt")
for f in "${inputs[@]}"; do [[ -f $f ]] || { echo "missing link input: $f" >&2; exit 2; }; done
{
  printf 'SEARCH_DIR("%s")\nSEARCH_DIR("%s")\nEXTERN(ps5_agc_gate2_run)\nGROUP (\n' "$sdk/target/lib" "$PS5_OPENGL_PREFIX/lib"
  printf '  "%s"\n' "${inputs[@]}"
  printf ')\n'
} > "$stage/vendor/libsupermodel.a"

# The starter's build.sh reads the title from sce_sys/param.json.
APP_STATIC_ARCHIVES=vendor/libsupermodel.a APP_DEFINITIONS= APP_INCLUDE_PATHS= \
PACBREW_PACKAGES= PACBREW_INCLUDE_PATHS= PACBREW_STATIC_ARCHIVES= APP_RUNTIME_MODULES= \
  bash -c 'cd "$1" && bash tools/build.sh Folder' _ "$stage"

echo "App folder: $stage/dist/$TITLE_ID"
