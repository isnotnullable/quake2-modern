# quake2-modern

A modernized build of id Software's Quake 2 GPL source, brought up to the final
3.21 release, that keeps the original look, feel and gameplay:

* Borderless and exclusive fullscreen, widescreen modes, Hor+ field of view
* Pixel-sharp UI scaling at high resolutions
* A faster, crash-fixed software renderer, with an optional true-colour,
  GL-like look, multithreading across every CPU core and a built-in profiler
* id's final 3.21 fixes on top of the 3.19 source id published on GitHub
* A Vulkan renderer (Vulkan 1.1, GTX 10-series and newer) that looks the same as OpenGL
* Optional water reflections in every renderer (software with true colour on), off by default
* Sound fixes, including the long-standing missing sound effects, and a
  sound output device choice
* Uncapped frame rate (monitor refresh, a custom limit or none) with
  unchanged movement physics, and one vsync setting for both renderers
* Classic, HD remaster or AI-upscaled cinematics
* Optional AI-upscaled textures (OpenGL and Vulkan; world textures, model skins, menu and HUD art in the software renderer's true-colour mode), off by default ([screenshots](MODERN_CHANGES.md#examples))
* WASD and mouselook defaults
* Settings menus for every option, with a one-step Pure Q2 / Modern preset
* An optional Modern game (its own folder, id's game code untouched in
  `baseq2`) for gameplay extras such as an objective compass, off by default
* Per-player railgun trail colours in multiplayer, off (id's blue) in Pure Q2
* Subtitles for spoken lines and cinematics, made on your own PC
  ([tools/subtitles](tools/subtitles)), off by default
* A mod installer (Modern only) that downloads a mod, checks its SHA-256
  and unpacks it into its own folder; the first ten mods' links are still
  being filled in. id's Capture the Flag game code is built with the game
  and needs only its maps pak
* SDL3 platform layer and CMake build for Windows, macOS and Linux
* A benchmark kit ([tools/benchmark](tools/benchmark)) that times every
  renderer and writes a results file, charted in
  [MODERN_CHANGES.md](MODERN_CHANGES.md#other-machines), and scripted test
  scenes ([tools/scenes](tools/scenes)) for comparing them

Documentation:

* [MODERN_CHANGES.md](MODERN_CHANGES.md): the one living document: scope rule,
  what's done, in progress and planned, every change, build instructions, a
  cvar reference and a per-commit changelog

## Renderers side by side

The same frame (base1, the start of the first level) at 2560x1440 in each
renderer: software with the true-colour filter (`sw_texfilter 1`), OpenGL and
Vulkan. Click an image for the full size.

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| [![Software renderer, true colour](docs/compare/base1-soft.jpg)](docs/compare/base1-soft.jpg) | [![OpenGL renderer](docs/compare/base1-gl.jpg)](docs/compare/base1-gl.jpg) | [![Vulkan renderer](docs/compare/base1-vk.jpg)](docs/compare/base1-vk.jpg) |

These shots were taken before
[PR #27](https://github.com/isnotnullable/quake2-modern/pull/27): in them the
software renderer's glass panel on the right is missing its emblem, which it
now shows like GL and Vulkan.

Water reflections (`r_reflect 1`, off by default) on base2, the same frame in
each renderer:

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| [![Software renderer, water reflection](docs/compare/water-reflect-soft.jpg)](docs/compare/water-reflect-soft.jpg) | [![OpenGL renderer, water reflection](docs/compare/water-reflect-gl.jpg)](docs/compare/water-reflect-gl.jpg) | [![Vulkan renderer, water reflection](docs/compare/water-reflect-vk.jpg)](docs/compare/water-reflect-vk.jpg) |

More scenes (water, under water, powerups, damage, railgun, rockets) are
scripted in [tools/scenes](tools/scenes), which explains how to take them
in every renderer.

## No support

This is a personal project, shared as-is. Bug reports, feature requests and
pull requests from outside the project are not being accepted. Feel free
to fork it and make your own changes under the terms of the license.

## Game data

This repository contains source code only. To play, you need the game data
(`baseq2/pak0.pak` etc.) from a copy of Quake 2 that you own. HD cinematics are
read from your own copy of the remaster. AI-upscaled cinematics and textures
are made on your own PC from your own game files with `tools/upscale-cinematics`
and `tools/upscale-textures`, and subtitles with `tools/subtitles`. None of these are stored here.

## License

GNU General Public License v2. See [gnu.txt](gnu.txt). Quake 2 is copyright
id Software. Original source: https://github.com/id-Software/Quake-2 (3.19),
with the 3.20 and 3.21 changes from id's December 2001 source release.
