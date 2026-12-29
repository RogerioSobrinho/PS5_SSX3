# Private Linux build

Use a dedicated Linux environment. The build translates your own European Xbox executable, then cross-compiles for the PS5. The original disc directory is read-only from the build script's perspective. Keep the work directory private: it will contain a copy of your executable, analysis files, translated C, object files and a locally linked application.

## Prerequisites

- Python 3 with Pillow 13 and the DejaVu Sans regular and bold fonts for the
  first-run screens. The build generates the backdrop and glyphs privately.

- A legally obtained, extracted European SSX 3 disc for the **original Xbox**. The root must contain `default.xbe` and the complete `data/` directory. Other platforms, NTSC-U and modified executables are unsupported. No disc files are supplied.
- Git, Bash, tar, CMake 3.20+, Ninja, Python 3.10+, Capstone 5, Clang/LLD 18, `llvm-nm`, `glslc` and the dependencies of the external tools below. Make sure `llvm-nm` is on `PATH`.
- A prepared [ps5-plume-triangle](https://github.com/Nazky/ps5-plume-triangle) checkout. Reference revision: `d54d9adb084bc038023ec4d8bbd8a4ba23f5880d`. Follow its build instructions for the native dependencies, SDK, RADV, application CRT and host tools. Verify that your SDK wrappers select LLVM 18. The local packaging step expects the external environment's `runtime/libc.prx`; supply only files you are authorized to use. No SDK, system library or toolchain is bundled here.
- Separate upstream source clones containing the revisions below. Git LFS downloads are unnecessary for this configuration.

## Build

Start in the checkout of this repository. Put the three external source trees and your private work directory outside it. Use absolute paths without spaces.

```bash
export GIT_LFS_SKIP_SMUDGE=1
export SSX3_SOURCE="$HOME/sources/SSX3-recomp"
export XBOX_SOURCE="$HOME/sources/xboxrecomp"
mkdir -p "$HOME/sources"
git clone --no-checkout https://github.com/koenhendriks/SSX3-recomp.git "$SSX3_SOURCE"
git clone --no-checkout https://github.com/sp00nznet/xboxrecomp.git "$XBOX_SOURCE"
python3 -m venv "$HOME/sources/ssx3-env"
export PY="$HOME/sources/ssx3-env/bin/python"
"$PY" -m pip install capstone==5.0.9
python3 tools/check_disc.py "$HOME/discs/SSX3"
bash build-local.sh "$HOME/discs/SSX3" "$HOME/sources/ps5-plume-triangle" "$HOME/ssx3-private"
```

The script uses `git archive` to read SSX3-recomp `78dcadfff0415e29c639bfedc5b671e2324e9a32` and xboxrecomp `37b61d589168adee3680fabd51805ee81427bf07`. It applies the upstream toolkit patch followed by the PS5 changes. The platform source and build files live in `ps5/`. The work directory must be new. Set `JOBS` to change the default four Ninja jobs. To retry a failed build, first examine the failure and select a fresh private path.

## Private deployment

The build generates `ps5/src/pal_files.inc` in the private work directory.
All 121 file names, sizes and CRC-32 values must match the reference PAL
dump. Preserve filename case when extracting your image. To run the installer
test on Linux, use the following from the private `port/` directory with
at least 3 GB free:

```bash
scratch=$(mktemp -d)
kernel=../xboxrecomp/src/kernel
cc -O2 -I"$kernel" ps5/tests/disc_test.c ps5/src/disc_install.c "$kernel/xiso.c" -o "$scratch/check"
"$scratch/check" "$HOME/discs/SSX3.iso" "$scratch/GameData" /dev/null
```

The test leaves your extracted files in the scratch directory for comparison.

The expected output is `port/build/ps5/ps5-app/PPSA92048/` under the work directory. `PPSA92048` is the title identifier used by this port. Check for an existing installation before copying anything. The output includes original placeholder `sce_sys/icon0.png` and `pic0.dds`, and has no game dump. The build converts the menu side-bar PNG into the private `src/vk/icon_side.h`; no generated header is kept in the repository. A launcher may require your own compatible artwork.

`ps5/assets/` holds the original game-free placeholder artwork: `icon0.png`
(512 × 512), `sidebar.png` (512 × 320 RGBA) and `pic0.dds` (3840 × 2160 BC7).
`ps5/tools/make_placeholder_art.py` regenerates the PNG
sources if the placeholder design changes (it needs Pillow and DejaVu Sans
Bold, not part of the build). `ps5/tools/png_to_side_header.py` converts the
side-bar PNG using only the Python standard library and runs automatically in
`build-local.sh`.

Copy your own `default.xbe` and `data/` into the output's `GameData/` directory. On a compatible PS5 homebrew environment the intended layout is `/data/homebrew/PPSA92048/GameData/default.xbe` and `/data/homebrew/PPSA92048/GameData/data/`. Keep your local output private even before adding your data: `eboot.bin` contains translated functions and `code.bin` contains a copy of its executable segment for MMIO decoding. Do not commit or upload your own build. Official release packages, if published, are assembled by the maintainer from this source and contain no game files.

Saves and system state use `/data/SSX3/save-local` and `/data/SSX3/system-local`. Optional `ps5.ini` and `dualsense.ini` files go under `/data/SSX3/`; see [examples](examples/). The configuration, logs and shader cache are shared with other builds using this directory. Use `triggers=0` to disable adaptive resistance, `pcm=0` for conventional rumble, or `fps=1` in `ps5.ini` for the frame counter.

## Checks without game files

```bash
python3 tools/check_source.py
clang-18 -Ips5/src -fsanitize=address,undefined ps5/tests/dualsense_test.c -pthread -lm -o "$HOME/ssx3-pad-test"
"$HOME/ssx3-pad-test"
```

The source check inspects the Git index. Review diffs, history and proposed release artifacts separately. The controller tests simulate API errors as well as successful output. They cannot establish controller feel or hardware performance.

## RecompStore integration research

The example catalog fragment uses `kind: iso`, an app-relative `GameData` destination and `default.xbe` as its readiness marker. The store's [disc reader](https://github.com/elripalda/RecompStore/blob/main/app/src/store_disc.cpp) reads the Xbox 360 `default.xex` for its `titleId` check. This original Xbox example uses the [engine's file checks](https://github.com/elripalda/RecompStore/blob/main/app/src/store_engine.cpp) instead. The build also checks the SHA-256 of the supplied executable. The four file checks identify the tested revision and cannot detect every incomplete dump.

This example is for integration review only. A store release would require a separately reviewed, redistributable installation method. No store listing, title reservation or console-side compiler is implied.
