# quake2-modern

Quake 2 on today's PCs, with the original look, feel and gameplay kept.

This is id Software's GPL source, brought up to the final 3.21 release, with a
modern platform layer and three renderers. Every new feature that changes how
the game looks or plays is an option, and the classic behaviour is always
there. Nothing about how the game plays is changed.

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| [![Software renderer, true colour](docs/compare/base1-soft.jpg)](docs/compare/base1-soft.jpg) | [![OpenGL renderer](docs/compare/base1-gl.jpg)](docs/compare/base1-gl.jpg) | [![Vulkan renderer](docs/compare/base1-vk.jpg)](docs/compare/base1-vk.jpg) |

## Highlights

* **Three renderers.** A faster, crash-fixed software renderer that uses every
  CPU core and can draw in true colour like OpenGL; OpenGL; and a new Vulkan
  renderer (any Vulkan 1.1 GPU) that looks the same as OpenGL.
* **Modern display.** Borderless fullscreen, widescreen modes with Hor+ field
  of view, pixel-sharp menus and HUD at any resolution, and an uncapped frame
  rate that leaves movement physics untouched.
* **Optional extras, off by default.** Water reflections in every renderer,
  AI-upscaled textures and menu art, and HD or AI-upscaled cinematics, all
  made on your own PC from your own game files.
* **Pure Q2 or Modern, one switch.** Settings menus for every option, and a
  preset that turns every modern extra off (Pure Q2) or on (Modern).
* **Modern extras, off in Pure Q2.** A separate Modern game (id's game code
  stays untouched) with an objective compass, per-player railgun colours,
  subtitles made on your own PC, and a mod installer that checks every
  download.
* **Fixes.** id's final 3.21 fixes, the long-missing sound effects, a sound
  device choice, WASD and mouselook defaults.
* **Old mods in a 64-bit engine.** An experimental 64-bit Windows build still
  runs 32-bit `gamex86.dll` mods, through the
  [bridge32](https://github.com/isnotnullable/bridge32) x86-32 emulator.
* **Discord, without Discord's SDK.** Optional Rich Presence, Join and Ask
  to Join, off by default; not yet checked against the real Discord app.
* **Hosting without port forwarding.** When you host a multiplayer game, it
  asks your router to open the port (UPnP / NAT-PMP) and tells you where
  friends can join, or what to do if the router won't.
* **Windows, macOS and Linux** on SDL3, built with CMake.
* **Tools** to benchmark every renderer, script test scenes, compare the
  renderers frame by frame and make the AI-upscaled art.

On the way, in open pull requests: automated renderer tests. After that come
the mod installer's download links, a server browser and controller support.
See
[Status](MODERN_CHANGES.md#status) and [Plan](MODERN_CHANGES.md#plan).

## Getting it and playing

1. **Get a build.** There are no releases yet. Download the zip for your system
   from the Artifacts of the latest
   [build run on `main`](https://github.com/isnotnullable/quake2-modern/actions/workflows/build.yml?query=branch%3Amain),
   or [build it yourself](docs/DETAILS.md#building).
2. **Add your game data.** This repository holds source code only. Copy the
   build next to the `baseq2` folder of a copy of Quake 2 that you own (the
   game library goes into `baseq2/`, and the build's `modern/` and `ctf/`
   folders next to it).
3. **Play.** Start `quake2.exe` (`quake2` on macOS and Linux). Pick the
   renderer in the Video menu, and Pure Q2 or Modern and the optional extras
   in Options.

## Documentation

* [docs/DETAILS.md](docs/DETAILS.md): the detailed guide: building, every
  feature and its settings, the renderers, the AI art and cinematics, 32-bit
  mods, and the tools.
* [MODERN_CHANGES.md](MODERN_CHANGES.md): the project's living document: the
  scope rule, status and plan, full design notes for every change, the
  complete cvar list, benchmark results and the per-commit changelog.

## No support

This is a personal project, shared as-is. Bug reports, feature requests and
pull requests from outside the project are not being accepted. Feel free
to fork it and make your own changes under the terms of the license.

## License

GNU General Public License v2. See [gnu.txt](gnu.txt). Quake 2 is copyright
id Software. Original source: https://github.com/id-Software/Quake-2 (3.19),
with the 3.20 and 3.21 changes from id's December 2001 source release. Builds
that include the Vulkan renderer are distributed under GPL v3, which the
Apache-2.0 Vulkan headers need (see [third_party/vulkan](third_party/vulkan)). No game
data (pak files, videos, music, maps, models) is stored here, and the
AI-upscaled files you make stay on your own PC.
