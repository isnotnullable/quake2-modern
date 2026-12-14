# quake2-modern

A modernized build of id Software's Quake 2 (3.21) GPL source release that
keeps the original look, feel and gameplay:

* Borderless and exclusive fullscreen, widescreen modes, Hor+ field of view
* Pixel-sharp UI scaling at high resolutions
* A faster, crash-fixed software renderer, with an optional true-colour,
  GL-like look, multithreading across every CPU core and a built-in profiler
* id's final 3.21 fixes on top of the 3.19 source id published on GitHub
* Sound fixes, including the long-standing missing sound effects, and a
  sound output device choice
* Classic, HD remaster or AI-upscaled cinematics
* Optional AI-upscaled textures (OpenGL), off by default
* WASD and mouselook defaults
* SDL3 platform layer and CMake build for Windows, macOS and Linux

Documentation:

* [MODERN_CHANGES.md](MODERN_CHANGES.md): every change, build instructions and
  a cvar reference
* [ROADMAP.md](ROADMAP.md): what's done, in progress and planned, kept current

## No support

This is a personal project, shared as-is. Bug reports, feature requests and
pull requests from outside the project are not being accepted. Feel free
to fork it and make your own changes under the terms of the license.

## Game data

This repository contains source code only. To play, you need the game data
(`baseq2/pak0.pak` etc.) from a copy of Quake 2 that you own. HD cinematics are
read from your own copy of the remaster. AI-upscaled cinematics and textures
are made on your own PC from your own game files with `tools/upscale-cinematics`
and `tools/upscale-textures`. None of these are stored here.

## License

GNU General Public License v2. See [gnu.txt](gnu.txt). Quake 2 is copyright
id Software. Original source: https://github.com/id-Software/Quake-2
