# Roadmap

This file is kept current: every pull request that changes the state of an item
also updates this file. [MODERN_CHANGES.md](MODERN_CHANGES.md) describes what is
already on `main`, with a short summary of this roadmap.

Ground rules for everything below:

- Keep the original Quake 2 look, feel and gameplay. New features are options,
  and the classic behaviour stays available.
- No game data in this repository (pak files, videos, music, maps, models).
  Players bring their own copy of the game.

## Done

- Software renderer crash fix
- Menu sound fix
- Sharp UI scaling at high resolutions
- Cinematics: correct aspect ratio and smoothing
- Modern defaults: WASD movement and mouselook
- Public source repository
- SDL3 platform layer (Windows, macOS, Linux), 64-bit fixes, Windows/macOS CI ([PR #2](https://github.com/isnotnullable/quake2-modern/pull/2)); macOS builds are not run yet because GitHub has given the CI job no Mac runner
- Cinematics menu option: classic videos, the remaster's HD videos from your own Steam install, or AI-upscaled videos made only from the original files ([PR #1](https://github.com/isnotnullable/quake2-modern/pull/1)); the AI videos are generated locally with `tools/upscale-cinematics` and never stored here
- Sound output device selection in Options; Enter confirms the quit screen ([PR #4](https://github.com/isnotnullable/quake2-modern/pull/4))
- Base version brought up to id's final 3.21 (all portable 3.20/3.21 fixes); version shows `3.21 modern r<N> <hash>` ([PR #7](https://github.com/isnotnullable/quake2-modern/pull/7))

## In progress

| Item | Where | Status |
|---|---|---|
| SDL3 platform layer (Windows, macOS, Linux), 64-bit software renderer fixes, Windows/macOS CI | [PR #2](https://github.com/isnotnullable/quake2-modern/pull/2) | In review |
| HD and AI-upscaled cinematics, classic videos still selectable | [PR #1](https://github.com/isnotnullable/quake2-modern/pull/1) | In review |
| Software renderer: true-colour (GL look) world, models, view weapon, sprites, particles, water, sky and translucency; multithreaded, CPU-topology-aware rendering; built-in profiler | [PR #3](https://github.com/isnotnullable/quake2-modern/pull/3) | Draft, being tested on the owner's PC; merges after #2 and #1 |
| Sound output device selection; quit screen accepts Enter | `sound-device` branch (on top of SDL3) | Built, no PR yet |
| Full settings menus | not started | Next after sound device |

## Planned, in this order

All rendering work comes first, then the other features.

1. **Vulkan renderer**, compatible with Pascal-era (GTX 10-series) GPUs.
2. **Modern water reflections** in every renderer (software, OpenGL, Vulkan).
3. **SIMD intrinsics pass on the software renderer** (SSE2/AVX2 on x86 with
   runtime detection, NEON on ARM Macs), keeping the plain C path as the
   reference.
4. **Multiplayer**
   - Mod installer that downloads from each mod's original source, with a
     backup mirror, and shows dependencies and expansion-pack requirements.
     Starts with the top 10 mods.
   - Join friends through invite links.
   - Server browser.
   - Discord Rich Presence without the proprietary SDK.
   - Bots.
5. **Controller support**, with no aim assist beyond what the original game had.
6. **First-run setup** (find the game data, pick display and controls).
7. **Quality of life**
   - Uncapped framerate
   - Multiple quicksave slots
   - Subtitles
   - Colorblind-friendly HUD options
   - Objective compass (maybe)
8. **macOS build**, tested in CI only.

## Backlog (not soon)

Nothing right now: water reflections and the intrinsics pass moved into the plan above.
