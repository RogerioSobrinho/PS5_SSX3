# Credits and licensing

## Port and foundations

- [RogerioSobrinho](https://github.com/RogerioSobrinho) — SSX 3 PS5 integration, hardware testing and maintenance.
- Koen Hendriks and Corné Dorrestijn — [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp), the original static recompilation project, game integration and Vulkan renderer.
- sp00nz and contributors — [xboxrecomp](https://github.com/sp00nznet/xboxrecomp), the Xbox recompilation toolkit. [xemu](https://github.com/xemu-project/xemu) contributors provided hardware research and components used by the toolkit.
- [elripalda](https://github.com/elripalda) — [defjam-ps5](https://github.com/elripalda/defjam-ps5), the basis for parts of this port's PS5 platform layer, build tooling, input, presentation and audio. Thanks to Vlad Yanhursky for [DefJamFFNY-recomp](https://github.com/vyanhursky/DefJamFFNY-recomp).
- Nazky — [ps5-plume-triangle](https://github.com/Nazky/ps5-plume-triangle), the external PS5 application and Vulkan build environment. mihawk-99 — [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) and RADV integration. John Törnblom and [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) contributors — homebrew development tools.
- [Recomp Achievements](https://github.com/elripalda/RecompAchievements), rcheevos and cJSON are dependencies of the upstream game project.

## Research and testing

- [ssxdecomp/ssx3](https://github.com/ssxdecomp/ssx3) — technical notes on rider physics and effects. The PS5 integration targets the Xbox PAL build.
- [ProsperoLight](https://github.com/LedyBacer/ProsperoLight), [SharpProspero](https://github.com/SvenGDK/SharpProspero) and [PS5 Mariachii](https://github.com/mihawk-99/PS5_Mariachii) — DualSense references.
- [RecompStore](https://github.com/elripalda/RecompStore) and Gary Riches' [PS5 Ghostship](https://github.com/griches/PS5_Ghostship) — installation workflow examples.
- [Bl4ckH4nd](https://gbatemp.net/threads/my-ps2-packs.621422/) — the HD texture pack used for private visual testing. No pack or modified game textures are included here.

## License scope

See [LICENSING.md](LICENSING.md) for the full licence breakdown. The repository
as a whole, and any title built from it, is offered under
[GPL-3.0](LICENSE). SSX3-recomp is GPL-2.0-or-later, which allows use and
combination under GPL-3.0; its original code is copyright Koen Hendriks and
Corné Dorrestijn. This repository supplies patches against separately obtained
upstream sources.

The following notices and exceptions apply:

- Portions adapted from Def Jam's PS5 platform code and tools retain the [MIT license and attribution](licenses/DefJam-MIT.txt).
- The toolkit patch follows the [xboxrecomp MIT license](licenses/xboxrecomp-MIT.txt). See its [third-party notices](licenses/xboxrecomp-NOTICE.txt) and [LGPL text](licenses/LGPL-2.1.txt) for components with separate terms.
- External SDKs, libraries, tools and their outputs remain subject to their own terms. Review those terms before use. No SDK or system module is hosted here.

These licenses do not grant rights to SSX 3, its game code, assets or trademarks. Keep locally generated builds out of public repositories; only official, maintainer-built release packages are published, and they contain no game data files. The original placeholder home-screen and menu side-bar art was generated for this port and contains no game artwork.
