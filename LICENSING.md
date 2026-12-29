# Licences

The repository as a whole, and any title built from it, is offered under the
GNU General Public License, version 3 ([`LICENSE`](LICENSE)). Its files come
from projects under several licences, each compatible with GPL-3.0; copyright
notices and third-party terms remain in place, and files may also be used
under their own licence where one applies.

## Files in this repository

| Path | Licence | Text or notice |
| --- | --- | --- |
| `ps5/src/`, `ps5/include/`, `ps5/cmake/`, `ps5/tools/`, `ps5/tests/` | GPL-3.0 as part of this repository; portions adapted from Def Jam's PS5 platform and tools retain MIT | [`LICENSE`](LICENSE), [`licenses/DefJam-MIT.txt`](licenses/DefJam-MIT.txt) |
| `ps5/assets/` | Original game-free placeholder art made for this port, GPL-3.0 as part of this repository | [`LICENSE`](LICENSE) |
| `build-local.sh`, `tools/`, `examples/`, `store/`, `.github/workflows/source.yml` | GPL-3.0 as part of this repository | [`LICENSE`](LICENSE) |
| `patches/port.patch` | GPL-3.0 as part of this repository; it patches SSX3-recomp, which is GPL-2.0-or-later | [`LICENSE`](LICENSE) |
| `patches/toolkit.patch` | MIT and LGPL-2.1-or-later, as xboxrecomp, so the fixes can go upstream | [`licenses/xboxrecomp-MIT.txt`](licenses/xboxrecomp-MIT.txt), [`licenses/xboxrecomp-NOTICE.txt`](licenses/xboxrecomp-NOTICE.txt), [`licenses/LGPL-2.1.txt`](licenses/LGPL-2.1.txt) |
| `README.md`, `BUILD.md`, `CREDITS.md`, `LICENSING.md` | GPL-3.0 as part of this repository | [`LICENSE`](LICENSE) |
| `licenses/` | Original third-party licence texts and notices | files in `licenses/` |

GPL-3.0 is compatible with SSX3-recomp's GPL-2.0-or-later terms and with the
MIT and LGPL-2.1-or-later components used here. The original SSX3-recomp code
is copyright Koen Hendriks and Corné Dorrestijn. Portions adapted from Def Jam's
PS5 platform code and tools retain the MIT license and attribution.

## What is built from elsewhere

Nothing below is stored in this repository except where noted by its own
licence files; the build obtains each from its project, under that project's
terms.

| Part | Project | Licence |
| --- | --- | --- |
| The game's host, renderer and build scripts | [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp) | GPL-2.0-or-later |
| Xbox recompilation toolkit | [xboxrecomp](https://github.com/sp00nznet/xboxrecomp), with components from [xemu](https://github.com/xemu-project/xemu) | MIT; LGPL-2.1-or-later components (see its [`NOTICE`](licenses/xboxrecomp-NOTICE.txt)) |
| Achievements | [Recomp Achievements](https://github.com/elripalda/RecompAchievements), rcheevos, cJSON | Recomp Achievements License 1.0 (GPL-compatible for a GPL game); MIT |
| PS5 build environment, app CRT, link recipe and `libc.prx` | [ps5-plume-triangle](https://github.com/Nazky/ps5-plume-triangle) | GPL-3.0-or-later for its tools; components under their own terms |
| Vulkan driver | RADV from [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) | MIT (Mesa) |
| PS5 platform layer and SDK | [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) and the [mihawk-99](https://github.com/mihawk-99/PS5_Vulkan) build stack | GPL-3.0 and their own terms |
| Host build tools | Clang/LLD, CMake, Ninja, Python, Capstone and others | Their own licences |

The HD texture pack used for private visual testing is Bl4ckH4nd's work and is
not covered by the GPL. No pack, texture or game asset is included here; see
[`CREDITS.md`](CREDITS.md).

The placeholder home-screen icon, backgrounds and menu side-bar art in
`ps5/assets/` were drawn from scratch for this port and contain no game
artwork, logos or extracted textures. They are part of the repository's
GPL-3.0 source.

## A built title

A built `eboot.bin` links the PS5 platform code with SSX3-recomp, xboxrecomp
and the external components above, so a title as built is under **GPL-3.0**.
It is made from the player's own disc executable and contains translated code
from that executable; it contains no disc image, original game assets or HD
texture pack. Local builds are private. Official release packages are prepared
by the maintainer from this source and carry no game data files.

These licences do not grant any rights to SSX 3, its game code, assets,
trademarks or any locally generated game executable. SSX 3 was developed by EA
Canada and published by Electronic Arts. This is an unofficial fan project, not
affiliated with or endorsed by Electronic Arts, Sony Interactive Entertainment
or Microsoft.
