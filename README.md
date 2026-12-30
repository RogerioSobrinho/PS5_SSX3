# SSX 3 for PlayStation 5

[![Source checks](https://github.com/RogerioSobrinho/PS5_SSX3/actions/workflows/source.yml/badge.svg)](https://github.com/RogerioSobrinho/PS5_SSX3/actions/workflows/source.yml)
[![Licence](https://img.shields.io/badge/licence-GPL--3.0%20as%20built-blue)](LICENSING.md)

A PS5 homebrew port of the **European original Xbox version** of SSX 3, built
from [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp) by Koen
Hendriks and Corné Dorrestijn and the
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) static recompilation
toolkit. On the console it draws through Vulkan on RADV, using the PS5 Vulkan
stack and build environment from
[ps5-plume-triangle](https://github.com/Nazky/ps5-plume-triangle) and
[PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa).

The game's translated code runs natively on the PS5 CPU and its graphics and
audio run through native PS5 services. This repository contains the PS5
platform code, patches, build tools and tests. It does not contain SSX 3, a
disc image, an Xbox executable, translated game code, HD textures or game
artwork. **Bring your own disc.**

## Status

**Latest release: [`v0.2.4`](https://github.com/RogerioSobrinho/PS5_SSX3/releases/tag/v0.2.4).**
This release adds 8× sharper rider shadows, sub-millisecond frame-timer pacing,
faster guest-CPU wakeup, persistent pipeline caching and DualSense rebind
recovery on top of the [first-run installer](#install).

The port has been confirmed on a jailbroken PS5 at 3840 × 2160 and 60 fps, with
the home-screen artwork, the 4:3 menu side-bar art, DualSense input and the
PlayStation button layout. Private development builds have run in Snow Jam and
Metro City. The public source configuration uses original placeholder art and
excludes the HD texture pack.

| Area | State |
| --- | --- |
| Game data | A complete European original Xbox rip (`default.xbe` and `data/`) in `GameData/`. `tools/check_disc.py` checks the tested revision before building; no disc file is supplied here. |
| Picture | 3840 × 2160 target at 60 fps, Vulkan on RADV, 2× MSAA, 8× rider shadows and 1.5× draw distance |
| Audio | Stereo output at 48 kHz through the PS5 audio service, with the game's emulated Xbox APU |
| Controller | DualSense input mapped to the game's Xbox controls, including analog sticks, triggers, d-pad and buttons |
| Feedback | Player-one waveform haptics with conventional rumble fallback, Light Bar, adaptive triggers, landings, rails, boost, rider contact, obstacles, surface changes and nearby avalanches |
| Saves and system | `/data/SSX3/save-local/` and `/data/SSX3/system-local/` |
| Logs and cache | `/data/SSX3/logs/` and `/data/SSX3/radv-shader-cache/` |
| HD textures | Optional player-supplied pack in `hd-textures/`; none is included |
| Default source build art | Original placeholder `icon0.png`, `pic0.dds` and in-game menu side-bar art made for this port |

Advanced haptics and adaptive triggers are experimental and still being tested
on hardware. Timing figures above come from private development builds. A
locally built executable is private; see [Build](#build).

## Install

Official release packages are attached to
[GitHub Releases](https://github.com/RogerioSobrinho/PS5_SSX3/releases). The
latest release is `PPSA92048.zip`; it contains the `PPSA92048`
folder with the port and licence files. You supply the original disc.
You can also build that folder yourself from source; see
[Build](#build).

**What the console needs**

- A PS5 running homebrew, with etaHEN or an equivalent environment loaded.
- A way to copy files to the console, such as an FTP server.
- A launcher that starts app folders under `/data/homebrew/`, or an equivalent
  way to install a homebrew app folder.
- Your own European SSX 3 disc for the **original Xbox**. Other
  platforms, NTSC-U and modified executables are unsupported.

**First-run installer (v0.2.1)**

1. Leave at least 3 GB free for extraction in addition to the image. Place
   your `.iso` or `.xiso.iso` in `/data/SSX3/` or at the root of a USB drive.
   Use exFAT for a full disc image larger than 4 GB. USB access depends on
   the console environment. The installer also checks `/data/`, `/data/iso/`
   and the `ISO/` folder on each USB drive.
2. Launch SSX 3. If the game files are missing or incomplete, use Up/Down
   to select the image, Cross to install or Triangle to rescan. Circle
   cancels the copy. Keep the drive connected until the game starts.
3. The installer checks file sizes and CRC-32 as it copies. It preserves an
   existing incomplete `GameData/` as `GameData.previous-N/`. After a power
   loss, a `GameData.install-N/` folder may remain. Check its contents
   before removing it to reclaim space. Your ISO is left untouched.

The installer runs inside the app independently of RecompStore's Easy Setup.
Version 0.2.0 needs the manual layout below.

**Manual layout**

Copy the app folder to `/data/homebrew/PPSA92048/` so that it looks like this:

```text
/data/homebrew/PPSA92048/
  eboot.bin
  code.bin
  sce_module/libc.prx
  sce_sys/param.json
  sce_sys/icon0.png
  sce_sys/pic0.dds
  GameData/
    default.xbe
    data/
```

Then copy your own extracted disc files into `GameData/`. You can check the
source folder first:

```bash
python3 tools/check_disc.py "$HOME/discs/SSX3"
```

`PPSA92048` is the title identifier used by this port. The repository ships
original placeholder `sce_sys/icon0.png` (512 × 512 PNG) and
`sce_sys/pic0.dds` (3840 × 2160 BC7) made for this port; they contain no game
artwork and can be replaced with your own compatible art.
The default source build embeds placeholder art for the 4:3 menu side bars. If using
ShadowMountPlus and the title does not appear on the home screen, check
`/data/shadowmount/debug.log`.

**First start**

The game reads `GameData/default.xbe` and `GameData/data/`. It does not convert
or rebuild itself on the console. Session logs go to
`/data/SSX3/logs/ssx3.log` and `/data/SSX3/logs/ssx3.log.err`; the previous
session is kept with a `.prev` suffix. Look for `[Setup]` entries if the
installer cannot find or copy your image.

`code.bin` must sit next to `eboot.bin`: the MMIO decoder reads instructions
from it because app code is execute-only on the PS5. A missing `code.bin` is
reported in the log.

## Controls

Controller input uses the game's PlayStation 2-style layout, mapped onto the
original Xbox controls:

| DualSense | Xbox control |
| --- | --- |
| Cross | A (jump) |
| Square | B + X (boost and tweak) |
| Circle | Left + right shoulder (handplant) |
| Triangle | Y (cancel / tweak) |
| L1 or L2 | Left trigger (analog L2) |
| R1 or R2 | Right trigger (analog R2) |
| Options | Start |
| Touchpad click | Back |
| L3 / R3 | Left / right stick click |
| Left stick / d-pad | Left stick / d-pad |
| Right stick | Right stick |

Up to four pads are opened, with the foreground user as player 1. The game's
two-player split-screen mode uses two pads. Advanced waveform haptics and
adaptive trigger resistance belong to player 1; other pads use conventional
rumble where the game requests it.

## Settings and files

Everything writable is under `/data/SSX3/`. The optional `.ini` files are read
at startup; restart the game after changing one. Missing files mean defaults,
and invalid lines are ignored.

| Path | Contents |
| --- | --- |
| `/data/SSX3/save-local/` | Game saves |
| `/data/SSX3/system-local/` | Game system state |
| `/data/SSX3/logs/` | `ssx3.log`, `ssx3.log.err` and their `.prev` copies |
| `/data/SSX3/radv-shader-cache/` | RADV shader cache and `pipeline_cache.bin` |
| `/data/SSX3/ps5.ini` | Optional PS5 options |
| `/data/SSX3/dualsense.ini` | Optional feedback options |

### `ps5.ini`

The example is in [`examples/ps5.ini`](examples/ps5.ini). Switch values are
`0` or `1` unless noted.

| Key | Default | Effect |
| --- | --- | --- |
| `fps` | `0` | `1` shows the on-screen frame counter |
| `diagnostics` | `0` | `1` enables detailed GPU, frame-timing, clock and controller traces in the log; this adds overhead |
| `cadence` | `1` | `1` keeps the periodic performance summary in the log; `0` disables it |
| `profile` | `1` | `1` keeps GPU and frame-timer measurements in the log; `0` disables them |
| `msaa` | `2` | MSAA samples: `0`, `2` or `4`; `2` is the tested setting at 4K |
| `shadow` | `8` | Rider shadow-map scale: `1`, `4` or `8`; `8` gives the sharpest shadows |
| `precision` | `1` | `1` aligns the frame timer to the vblank grid with sub-millisecond accuracy; `0` uses the coarser millisecond timer |
| `fastpoll` | `1` | `1` polls the guest-CPU scheduler every 1 ms instead of 2 ms for quicker wakeup |
| `quantum` | `2` | Guest-CPU timeslice in milliseconds: `2` or `4` |
| `deep` | `0` | `1` writes detailed renderer and guest-CPU traces for diagnostics; this adds overhead |
| `drawdist` | unset (1.5×) | `1` selects the original view distance, `2` widens it; omit it for the tested 1.5× distance |

### `dualsense.ini`

The example is in [`examples/dualsense.ini`](examples/dualsense.ini). Intensity
values run from `0` to `100`; switches are `0` or `1`.

| Key | Default | Effect |
| --- | --- | --- |
| `enabled` | `1` | Master switch for haptics and trigger resistance; the Light Bar is controlled separately |
| `gain` | `70` | Overall haptic intensity |
| `terrain` | `65` | Terrain and carving feedback intensity |
| `impacts` | `100` | Landing and obstacle impact intensity |
| `collisions` | `100` | Scale applied to rider and obstacle impacts (multiplies `impacts`) |
| `environment` | `70` | Nearby avalanche feedback scale (multiplies `terrain`) |
| `triggers` | `50` | Adaptive trigger resistance; `0` releases L2 and R2 |
| `lights` | `1` | Light Bar |
| `pcm` | `1` | Stereo waveform haptics; `0` forces conventional two-motor rumble |
| `selftest` | `0` | `1` requests the stereo haptic self-test in the menu |
| `snow` | `1` | `0` turns off snow carve and transition haptic textures |

The output worker is silent in the air and while paused, and trigger resistance
is released there. The resistance is deliberately conservative: it starts at
position 5 of 0–9, with strength 1 in normal motion and up to 2 of 8 under boost
or on a rail (the configurable ceiling is 3 of 8). These effects are still
undergoing console testing.

## HD textures (optional)

No HD texture pack and no PlayStation button-prompt atlas are included in the
repository or release zip. The DDS files are Bl4ckH4nd's work and derived from
the game's textures, so they are not covered by this project's GPL licence and
are not redistributed here. At startup the runtime looks for a pack in
`/data/homebrew/PPSA92048/hd-textures/` containing `ssx3_map.txt` and the `.dds`
files it names. If no pack is present, the game uses its own textures and the
log contains `[HDTEX] no texture packs: the game's own textures`. Clearing
`/data/SSX3/radv-shader-cache/` is safe; the game recreates it.

The runtime reads only BC7 DDS files (DX10 header, DXGI format 98/99) listed in
`ssx3_map.txt`. The pack used for private visual testing is
[Bl4ckH4nd's PS2 HD texture pack](https://gbatemp.net/threads/my-ps2-packs.621422/)
as paired for Xbox in [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp).
To use it:

1. Download [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp/releases/latest)
   (`SSX3-recomp.zip` includes its `hd-textures/` folder).
2. Extract `SSX3-recomp/hd-textures/` into
   `/data/homebrew/PPSA92048/hd-textures/`, keeping `ssx3_map.txt` and the
   `.dds` files together.
3. Start the game. The log reports the loaded pack; only textures listed in the
   map are replaced, and unmatched textures keep the Xbox originals.

Supply only files you are entitled to use. That upstream pack does not include
the adapted PlayStation button-prompt atlas, so prompts remain the Xbox set.

## Build

Building requires a Linux environment (an ARM64 VM cross-compiling to PS5
x86-64 is supported), your own extracted PAL disc, and a prepared
[ps5-plume-triangle](https://github.com/Nazky/ps5-plume-triangle) checkout with
its SDK, RADV and host tools built. [BUILD.md](BUILD.md) lists every
prerequisite, the pinned upstream revisions, the exact commands and the
deployment layout.

In short, from the root of this repository:

```bash
export SSX3_SOURCE="$HOME/sources/SSX3-recomp"
export XBOX_SOURCE="$HOME/sources/xboxrecomp"
export PY="$HOME/sources/ssx3-env/bin/python"
python3 tools/check_disc.py "$HOME/discs/SSX3"
bash build-local.sh "$HOME/discs/SSX3" "$HOME/sources/ps5-plume-triangle" "$HOME/ssx3-private"
```

The output is `$HOME/ssx3-private/port/build/ps5/ps5-app/PPSA92048/`; see
[BUILD.md](BUILD.md) for how to obtain and prepare the pinned sources and the
Python environment. The build directory must be new and private: it contains
the player's executable, analysis files, translated C, object files and a
linked application. **Do not upload your own build or generated source.**
Official release packages, if published, are assembled by the maintainer from
the same public source and contain no disc image or game assets.

What the console port adds:

- **Vulkan with no loader.** RADV is linked into the title. Presentation uses a
  direct GPU blit with a direct MSAA resolve, 4K output, resolution scaling, a
  persistent validated pipeline cache, recovery from swapchain or device loss,
  and original placeholder art in the 4:3 menu pillarbox bars.
- **Frame pacing.** Sub-millisecond frame-timer alignment, a faster guest-CPU
  scheduler poll and a bounded guest-CPU quantum keep frame delivery steady.
- **Native audio.** Stereo output at 48 kHz through `SceAudioOut`, with a ring
  buffer, fade and preroll, reopen backoff and a dedicated output worker.
- **Native input and feedback.** DualSense input through `scePad`, mapped to
  the Xbox input interface. Player-one haptics, Light Bar and adaptive triggers
  run on a dedicated worker fed by a bounded queue, so the game thread never
  blocks on controller output.
- **Guest execution fixes.** A guest CPU lock, guest preemption/blocking fixes
  for the long loading stall, and buffered logging flushed off-thread to avoid
  app-filesystem stalls on the game threads.
- **Pinned, reviewed source.** The build combines SSX3-recomp and xboxrecomp at
  fixed revisions with the patches in [`patches/`](patches) and the platform
  code in [`ps5/`](ps5). [`tools/check_source.py`](tools/check_source.py)
  checks the tracked file inventory.

### Checks without game files

```bash
python3 tools/check_source.py
clang-18 -Ips5/src -fsanitize=address,undefined \
  ps5/tests/dualsense_test.c -pthread -lm -o "$HOME/ssx3-pad-test"
"$HOME/ssx3-pad-test"
```

The controller tests simulate API errors and successful output; they cannot
establish controller feel or console performance. The GitHub
[Source checks](https://github.com/RogerioSobrinho/PS5_SSX3/actions/workflows/source.yml)
workflow also applies the patches against the pinned upstream revisions.

## Limitations and notes

- Only the European original Xbox release is supported. `tools/check_disc.py`
  verifies the SHA-256 of `default.xbe` and CRC-32 and size for four key files;
  it does not prove every remaining disc file is intact.
- The first-run installer checks all 121 files during extraction. Subsequent
  launches check names and sizes only. A same-size damaged file requires a
  fresh install. Back up and move the affected `GameData/` before retrying.
- [RecompStore](https://recompstore.com/game/PPSA92048) manages its own
  catalog. `store/setup.example.json` describes the proposed store-side
  extraction settings. Console testing of the in-app installer is pending.
- Advanced haptic and trigger behaviour is still being validated on hardware.
  Some material names outside the snow surface groups remain unconfirmed.
- Session logs may contain local paths and are meant for troubleshooting. Do
  not attach disc files, generated code, executables or unredacted logs to
  issues.

## Credits and licence

This port builds on the work of others:

- **SSX3-recomp** by Koen Hendriks and Corné Dorrestijn — the original game
  integration, Vulkan renderer and build scripts, under GPL-2.0-or-later.
- **xboxrecomp** by sp00nz and contributors, with components from xemu — the
  Xbox recompilation toolkit, under MIT with LGPL-2.1-or-later components. See
  [licenses/xboxrecomp-MIT.txt](licenses/xboxrecomp-MIT.txt),
  [licenses/xboxrecomp-NOTICE.txt](licenses/xboxrecomp-NOTICE.txt) and
  [licenses/LGPL-2.1.txt](licenses/LGPL-2.1.txt).
- **Def Jam PS5** by [elripalda](https://github.com/elripalda/defjam-ps5),
  built on Vlad Yanhursky's
  [DefJamFFNY-recomp](https://github.com/vyanhursky/DefJamFFNY-recomp) — parts
  of this port's PS5 platform layer, build tooling, input, presentation and
  audio are adapted from it. Those portions retain the
  [MIT license and attribution](licenses/DefJam-MIT.txt) (copyright Vlad
  Yanhursky). No game code or assets from Def Jam: Fight for NY are included or
  licensed here.
- **ps5-plume-triangle** by Nazky, **PS5_Mesa** by mihawk-99 and PS5 Payload
  SDK contributors — the external PS5 Vulkan, build and runtime stack.

Additional references and testing credits are in [CREDITS.md](CREDITS.md).

The repository as a whole, and any title built from it, is offered under the
GNU General Public License, version 3. See [LICENSING.md](LICENSING.md) for the
file and component breakdown. The licences cover the port's own code and
compatible upstream components; they do not grant rights to SSX 3, its game
code, assets or trademarks.

No game data is stored in this repository. SSX 3 was developed by EA Canada and
published by Electronic Arts. This is an unofficial fan project, not affiliated
with or endorsed by Electronic Arts, Sony Interactive Entertainment or
Microsoft.
