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
| Software renderer: true-colour (GL look) world, models, view weapon, sprites, particles, water, sky and translucency; multithreaded, CPU-topology-aware rendering; main thread on the fastest core; built-in profiler | [PR #3](https://github.com/isnotnullable/quake2-modern/pull/3) | In review; being measured on the owner's PC (see Software renderer performance below) |
| Full settings menus | not started | Next |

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

### By core count (v17)

![Software renderer fps by thread count, 1440p and 1080p](docs/fps-by-threads.svg)

One render thread per physical core, pinned (`sw_threadaffinity 4`); raw numbers in [docs/fps-sweep-v17.csv](docs/fps-sweep-v17.csv).

| Threads | 1440p filter on | 1440p filter off | 1080p filter on | 1080p filter off |
|---|---|---|---|---|
| 1 | 13.6 | 52.3 | 21.9 | 81.0 |
| 2 | 17.9 | 50.7 | 31.5 | 78.5 |
| 4 | 29.5 | 80.8 | 50.9 | 116.4 |
| 6 | 35.9 | 86.3 | 56.4 | 104.7 |
| 8 | 43.9 | 77.5 | 66.6 | 107.3 |
| 12 | 47.1 | 84.6 | 70.4 | 117.9 |
| 16 | 50.3 | 85.7 | 73.8 | 113.2 |
| 24 | 52.7 | 83.7 | 74.2 | 113.3 |
| 32 | 52.8 | 84.1 | 74.4 | 111.2 |

- With the filter on, speed keeps rising up to about 16 to 24 cores, so an 8-core CPU gets about 80% of the 32-core result.
- With the filter off, 4 to 6 cores are enough. Past that, the single-threaded part of the frame (edge sorting, model setup, the game) is the limit.
- Unpinned with SMT (`sw_threadaffinity 1`, 32 threads on 64 logical CPUs) was a little faster: 54.1 and 91.1 fps at 1440p.

The chart is drawn by `scripts/fps_chart.py`. It will be re-measured with v18, which removes per-band overhead and pins the main thread to the fastest core.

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

- **64-bit Windows build with a 32-bit mod compatibility layer.** Run legacy
  32-bit `gamex86.dll` mods inside an embedded x86-32 emulator in the 64-bit
  engine: the mod's memory is mapped into the low 4 GB, and the game/engine
  API calls are thunked across the 32/64-bit boundary.
  - The emulator is **bridge32**: a separate, reusable library in its own
    repository (`bridge32`), under
    a permissive licence (MIT or zlib), written without any GPL-derived code,
    so it can be used in other projects and isn't tied to this GPL one.
  - Until this lands, the Windows build stays 32-bit so every existing mod works.
