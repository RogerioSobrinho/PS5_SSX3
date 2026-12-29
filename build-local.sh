#!/usr/bin/env bash
# Build a private application from source and a player-supplied PAL dump.
set -euo pipefail
umask 077
root=$(cd -- "$(dirname -- "$0")" && pwd -P)
disc=$(realpath "${1:?Usage: bash build-local.sh DISC_DIR PLUME_DIR NEW_WORK_DIR}")
tri=$(realpath "${2:?Supply a prepared ps5-plume-triangle checkout}")
work=$(realpath -m "${3:?Supply a new private work directory}")
case "$work/" in
    "$root/"*|"$disc/"*|"$tri/"*|*" "*) echo "Use a separate work path without spaces." >&2; exit 1;;
esac
python3 "$root/tools/check_disc.py" "$disc"
export PS5_CLANG=${PS5_CLANG:-clang-18}
export PS5_PAYLOAD_SDK=${PS5_PAYLOAD_SDK:-"$tri/.deps/native/ps5-payload-sdk"}
vulkan=${SSX3_PS5_VULKAN:-"$tri/.deps/native/radv-release"}
export PY=${PY:-$(command -v python3)}
"$PY" -c "import capstone"
test -f "$PS5_PAYLOAD_SDK/toolchain/prospero.cmake"
test -f "$vulkan/include/vulkan/vulkan_core.h"
mkdir "$work"
cd "$work"
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    echo "Keep generated output outside Git repositories." >&2
    exit 1
fi
game=$work/port
export TK=$work/xboxrecomp
export XBE=$work/media/default.xbe
mkdir "$game" "$TK" media
cp "$disc/default.xbe" "$XBE"
export GIT_LFS_SKIP_SMUDGE=1
git -C "${SSX3_SOURCE:?Set SSX3_SOURCE to the upstream SSX3-recomp clone}" \
    archive 78dcadfff0415e29c639bfedc5b671e2324e9a32 -- CMakeLists.txt LICENSE \
    achievements analysis cmake patches scripts src third_party tools tests | tar -x -C "$game"
git -C "${XBOX_SOURCE:?Set XBOX_SOURCE to the upstream xboxrecomp clone}" \
    archive 37b61d589168adee3680fabd51805ee81427bf07 | tar -x -C "$TK"
git -C "$TK" apply "$game/patches/xboxrecomp-local.patch"
git -C "$TK" apply "$root/patches/toolkit.patch"
git -C "$game" apply "$root/patches/port.patch"
cp -R "$root/ps5" "$game/"
cp "$root/licenses/DejaVu.txt" "$game/ps5/assets/"
python3 "$root/ps5/tools/make_setup_ui.py" "$game/ps5"
python3 "$root/tools/check_disc.py" "$disc" --manifest "$game/ps5/src/pal_files.inc"
mv "$game/ps5/src/vkr_ps5.c" "$game/src/vk/"
# Menu side-bar art: prefer ps5/assets/sce_sys/ when present, else the placeholder.
side="$root/ps5/assets/sidebar.png"
[[ -f "$root/ps5/assets/sce_sys/sidebar.png" ]] && side="$root/ps5/assets/sce_sys/sidebar.png"
"$PY" "$root/ps5/tools/png_to_side_header.py" "$side" \
    "$game/src/vk/icon_side.h"
cd "$game"
bash scripts/regen.sh
cmake -S . -B build/ps5 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=ps5/cmake/ps5-toolchain.cmake \
    -DPS5_PAYLOAD_SDK="$PS5_PAYLOAD_SDK" -DSSX3_PS5_VULKAN="$vulkan" \
    -DSSX3_DEPS_CHECK=OFF -DSSX3_VULKAN=ON
ninja -C build/ps5 -j "${JOBS:-4}" ssx3_recomp
bash ps5/tools/ps5_package.sh build/ps5 "$tri"
echo "Private output: $game/build/ps5/ps5-app/PPSA92048"
echo "Keep all generated files private. Supply your own default.xbe and data/ in GameData/."
