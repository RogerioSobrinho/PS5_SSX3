# SSX 3 for PlayStation 5

An unofficial, source-only port of the **European original Xbox version** of SSX 3 to PS5 homebrew. Based on [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp) by Koen Hendriks and Corné Dorrestijn, with the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit.

**Bring your own disc.** This repository contains PS5 platform code, patches, build tools and tests. It does not include a playable download, a disc image, an Xbox executable, translated game functions, artwork, music or textures. Please keep your disc files and generated builds private.

## Status

The port targets 3840 × 2160 at 60 fps. Private development builds have run on hardware in Snow Jam and Metro City. The public source configuration excludes the development artwork and HD texture pack. It still needs a separate hardware test.

| Component | Implementation |
| --- | --- |
| Graphics | Vulkan on RADV, direct GPU presentation, persistent pipeline cache, 4× MSAA and higher-resolution shadows |
| Audio | Stereo output at 48 kHz through the PS5 audio service |
| Controller | DualSense input, player-one waveform haptics, conventional rumble fallback, adaptive triggers and light bar |
| Feedback | Landings, rails, boost, rider contact, obstacles, surface changes and nearby avalanches. The newer effects still need playtesting. |

## Getting started

1. Read the [Linux build guide](BUILD.md) and prepare your own extracted PAL disc.
2. Run `python3 tools/check_disc.py /path/to/disc` to check your revision locally.
3. Build in a private directory outside this checkout. Use only dependencies you are entitled to use.

There is **no RecompStore release yet**. The [Easy Setup example](store/setup.example.json) describes how the store could check and copy a player's disc files. Static translation and native compilation currently run on Linux. Selecting a disc in the store alone cannot produce this port's executable.

See [credits and licensing](CREDITS.md) for the work this port builds on. SSX 3 was developed by EA Canada and published by Electronic Arts. This fan project is independent of Electronic Arts, Sony and Microsoft.

For bug reports, include the build revision, console environment, track and reproduction steps. Do not attach disc files, generated source, executables or unredacted logs.
