#!/usr/bin/env bash
# [ps5 port] Link the PS5 build of SSX 3 and package it as a PS5 homebrew app
# folder (eboot.bin, sce_module/libc.prx, sce_sys/param.json, original
# placeholder art).
#
#   ps5/tools/ps5_package.sh <cmake build dir> <ps5-plume-triangle checkout>
#
# The link and packaging reuse Nazky's ps5-plume-triangle tooling (mihawk-99's
# RADV link recipe, app CRT, libc.prx and FSELF signer). Run its `make deps`
# once. Private build only: the executable contains translated game code.
# Supply your own extracted disc in GameData.
set -euo pipefail

build=$(realpath "${1:?cmake build dir}")
tri=$(realpath "${2:?ps5-plume-triangle checkout}")
title_id=PPSA92048
port=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)

sdk_root=${PS5_PAYLOAD_SDK:-$tri/.deps/native/ps5-payload-sdk}
radv_archive=${RADV_ARCHIVE:-$tri/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a}
tool=$tri/build/host/ps5-native-tool
if [[ ! -f $tri/build/obj/app_crt.o || ! -f $tri/build/stubs/libSceAgc.so ]]; then
    echo "==> [runtime] app CRT and AGC stubs from ps5-plume-triangle"
    mkdir -p "$tri/build/obj" "$tri/build/stubs" "$tri/build/host"
    cc() { PS5_PAYLOAD_SDK="$sdk_root" sh "$tri/tooling/prospero-clang18" "$@"; }
    cc -std=c++20 -O2 -Wall -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
        -c "$tri/tooling/native/app_crt.cpp" -o "$tri/build/obj/app_crt.o"
    cc -std=c++20 -O2 -Wall -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
        -c "$tri/tooling/native/app_cpp_runtime.cpp" -o "$tri/build/obj/app_cpp_runtime.o"
    for pair in libSceAgc:agc_canary_link_stub.c libSceAgcDriver:agc_driver_canary_link_stub.c; do
        lib=${pair%%:*}; src=${pair#*:}
        cc -std=c11 -O2 -fPIC -c "$tri/vendor/ps5/sdk/stubs/$src" -o "$tri/build/obj/${lib}_stub.o"
        "$sdk_root/bin/prospero-lld" --shared -soname "${lib}.prx" \
            -o "$tri/build/stubs/${lib}.so" "$tri/build/obj/${lib}_stub.o"
    done
    [[ -x $tool ]] || { cp -f "$tri/tooling/native/ps5-native-tool" "$tool"; chmod +x "$tool"; }
fi
for f in "$sdk_root/bin/prospero-lld" "$radv_archive" "$tool" "$tri/build/obj/app_crt.o" \
         "$tri/build/obj/app_cpp_runtime.o" "$tri/build/stubs/libSceAgc.so" "$tri/runtime/libc.prx"; do
    [[ -e $f ]] || { echo "missing $f (build ps5-plume-triangle first)" >&2; exit 2; }
done

# Staging root for radv_link_recipe: it reads tooling/ and vendor/ and writes build/.
stage=$build/ps5-link
mkdir -p "$stage/build"
ln -sfn "$tri/tooling" "$stage/tooling"
ln -sfn "$tri/vendor" "$stage/vendor"

# The objects and static libraries CMake links into ssx3_recomp, in its order.
link_cmd=$(ninja -C "$build" -t commands ssx3_recomp | tail -1)
mapfile -t inputs < <(cd "$build" && for w in $link_cmd; do
    case $w in
        *.o|*.a) [[ $w = /* ]] && echo "$w" || echo "$build/$w" ;;
    esac
done)
echo "==> [link] ${#inputs[@]} objects and libraries from CMake"

export PS5_CLANG=${PS5_CLANG:-$(command -v clang-19 || command -v clang)}
source "$tri/tools/radv-link.sh"
radv_link_recipe "$stage" "$sdk_root" "$radv_archive"

# The system modules an app may import. libkernel_sys and libScePosixForWebKit
# are left out: a normal app cannot load them.
sys_libs=()
for so in "$sdk_root"/target/lib/*.so; do
    case $(basename "$so") in
        libkernel_sys.so|libScePosixForWebKit.so) ;;
        *) sys_libs+=("$so") ;;
    esac
done

echo "==> [link] SSX 3 + RADV into a PS5 PIE ELF"
"$sdk_root/bin/prospero-lld" "${radv_linker_script[@]}" --eh-frame-hdr "${radv_link_flags[@]}" \
    --version-script "$tri/tooling/native/app-symbols.map" --exclude-libs=ALL \
    -e _start -o "$stage/build/llvm-pie.elf" \
    "$tri/build/obj/app_crt.o" "$tri/build/obj/app_cpp_runtime.o" \
    --start-group "${inputs[@]}" --end-group \
    "$tri/build/stubs/libSceAgc.so" "$tri/build/stubs/libSceAgcDriver.so" \
    "${radv_link_inputs[@]}" \
    --as-needed "${sys_libs[@]}"

echo "==> [package] eboot.bin for $title_id"
"$tool" link --in "$stage/build/llvm-pie.elf" --out "$stage/build/eboot.elf" \
    --stub-dir "$sdk_root/target/lib" --stub "$tri/build/stubs/libSceAgc.so" \
    --stub "$tri/build/stubs/libSceAgcDriver.so" --module-sdk 0x02000009 \
    --companion-sdk 0x08050001 --file-name eboot.elf
app=$build/ps5-app/$title_id
[[ ! -e "$app" ]] || { echo "Output already exists: $app" >&2; exit 1; }
mkdir -p "$app/sce_sys" "$app/sce_module"
# The code as data, for the MMIO trap (code is execute-only on the PS5).
python3 "$port/ps5/tools/make_code_bin.py" "$stage/build/llvm-pie.elf" "$app/code.bin"
"$tool" self --sign --in "$stage/build/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
cp "$tri/runtime/libc.prx" "$app/sce_module/libc.prx"
cat > "$app/sce_sys/param.json" <<EOF
{
  "ageLevel": { "default": 0 },
  "applicationCategoryType": 0,
  "applicationDrmType": "free",
  "attribute": 0,
  "attribute2": 0,
  "attribute3": 524352,
  "conceptId": "${title_id:4}",
  "contentBadgeType": 1,
  "contentId": "UP9000-${title_id}_00-SSX3REMP00000000",
  "contentVersion": "01.000.000",
  "downloadDataSize": 256,
  "gameIntent": { "permittedIntents": [ { "intentType": "launchActivity" } ] },
  "localizedParameters": {
    "defaultLanguage": "en-US",
    "en-US": { "titleName": "SSX 3" }
  },
  "masterVersion": "01.00",
  "pubtools": { "creationDate": "2026-12-28 00:00:00", "loudnessSnd0": "-28.00", "toolVersion": "2.00" },
  "requiredSystemSoftwareVersion": "0x0000000000000000",
  "sdkVersion": "0x0000000000000000",
  "titleId": "${title_id}",
  "versionFileUri": ""
}
EOF
# Home-screen art: prefer ps5/assets/sce_sys/ when present, else the placeholder.
art="$port/ps5/assets"
[[ -d "$port/ps5/assets/sce_sys" ]] && art="$port/ps5/assets/sce_sys"
for asset in icon0.png pic0.dds; do
    src="$art/$asset"
    [[ -f $src ]] || src="$port/ps5/assets/$asset"
    [[ -f $src ]] && cp "$src" "$app/sce_sys/$asset"
done
[[ -d "$port/ps5/assets/hd-textures" ]] && cp -r "$port/ps5/assets/hd-textures" "$app/hd-textures"
mkdir -p "$app/GameData"
mkdir -p "$app/licenses"
cp "$port/ps5/assets/DejaVu.txt" "$app/licenses/DejaVu.txt"
cat > "$app/GameData/PUT GAME FILES HERE.txt" <<'EOF'
For first-run setup, put your European original Xbox SSX 3 ISO in
/data/SSX3/ or at the root of a USB drive and launch SSX 3.
Alternatively, place the extracted files here:
  default.xbe
  data/
EOF
"$tool" self --inspect --file "$app/eboot.bin" | tail -3
echo "==> $app ($(stat -c %s "$app/eboot.bin") bytes)"
