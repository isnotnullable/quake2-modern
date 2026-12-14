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
- Base version brought up to id's final 3.21 (all portable 3.20/3.21 fixes); version shows `3.21 modern r<N> <hash>` ([PR #5](https://github.com/isnotnullable/quake2-modern/pull/5))

## In progress

| Item | Where | Status |
|---|---|---|
| Software renderer: true-colour (GL look) world, models, view weapon, sprites, particles, water, sky and translucency; multithreaded, CPU-topology-aware rendering; main thread on the fastest core; built-in profiler | [PR #3](https://github.com/isnotnullable/quake2-modern/pull/3) | In review; being measured on the owner's PC (see Software renderer performance below) |
| Sound output device selection; quit screen accepts Enter | [PR #4](https://github.com/isnotnullable/quake2-modern/pull/4) | In review |
| Full settings menus | not started | Next after sound device |

## Software renderer performance

![Software renderer fps by build and by CPU setup](docs/fps-history.svg)

All numbers are from `timedemo demo1` at 2560 × 1440 on one PC: AMD Threadripper 2990WX (32 cores / 64 threads, Zen+) with a GTX 1080 Ti. Other CPUs will differ. "Filter on" is `sw_texfilter 1`: before v9 it meant the old ordered-dither blend, and from v9 on it means the true-colour, GL-like look. "Filter off" is the classic 8-bit renderer.

| Build | What changed | Filter on | Filter off |
|---|---|---|---|
| v8 | bug fixes, single-threaded | 40.7 | 52.7 |
| v9 | true-colour world, single-threaded | 15.1 | 52.9 |
| v11 | multithreaded world and surface cache | 49.1 | 77.7 |
| v15 | multithreaded models, CPU topology | 58.0 | 88.5 |
| v17 | true-colour sprites, beams, water, sky, particles | 52.9 | 86.2 |

| CPU setup (v17) | Filter on | Filter off |
|---|---|---|
| 8 cores, 8 threads | 43.3 | 87.9 |
| 8 cores, 16 threads (one die) | 49.2 | 93.5 |
| 32 cores, 64 threads (auto) | 52.9 | 86.2 |

A sweep from 1 to 32 cores at 1440p and 1080p is being measured, together with the v18 fixes. The chart is drawn by `scripts/fps_bars.py` from `docs/fps-history.json`.

## Planned, in this order

1. **Vulkan renderer**, compatible with Pascal-era (GTX 10-series) GPUs.
2. **Multiplayer**
   - Mod installer that downloads from each mod's original source, with a
     backup mirror, and shows dependencies and expansion-pack requirements.
     Starts with the top 10 mods.
   - Join friends through invite links.
   - Server browser.
   - Discord Rich Presence without the proprietary SDK.
   - Bots.
3. **Controller support**, with no aim assist beyond what the original game had.
4. **First-run setup** (find the game data, pick display and controls).
5. **Quality of life**
   - Uncapped framerate
   - Multiple quicksave slots
   - Subtitles
   - Colorblind-friendly HUD options
   - Objective compass (maybe)
6. **macOS build**, tested in CI only.

## Backlog (not soon)

1. Modern water reflections in every renderer (software, OpenGL, Vulkan).
2. After reflections land: a SIMD intrinsics optimization pass on the software
   renderer (SSE/AVX2 on x86, NEON on ARM Macs), keeping the plain C path as
   the reference.
