# Roadmap

This file is kept current: every pull request that changes the state of an item
also updates this file. [MODERN_CHANGES.md](MODERN_CHANGES.md) describes what is
already on `main`, with a short summary of this roadmap.

## Scope rule

**No gameplay changes and no scope creep.** This project modernizes how
Quake 2 runs and looks on today's PCs; it doesn't change how the game plays.
Any feature that risks changing gameplay (movement, weapons, damage, AI,
what the player knows or sees that the original didn't show) gets cut, even
if it's already on this list. Items marked **⚠ review** below are candidates
that may conflict with this rule and need a keep-or-cut decision from the
owner before any work starts.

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
- SDL3 platform layer (Windows, macOS, Linux), 64-bit fixes, Windows/macOS CI ([PR #2](https://github.com/isnotnullable/quake2-modern/pull/2)); the macOS build compiles in CI on every push to `main` (files under the run's Artifacts) but hasn't been run on a real Mac
- Cinematics menu option: classic videos, the remaster's HD videos from your own Steam install, or AI-upscaled videos made only from the original files ([PR #1](https://github.com/isnotnullable/quake2-modern/pull/1)); the AI videos are generated locally with `tools/upscale-cinematics` and never stored here
- Sound output device selection in Options; Enter confirms the quit screen ([PR #4](https://github.com/isnotnullable/quake2-modern/pull/4))
- Base version brought up to id's final 3.21 (all portable 3.20/3.21 fixes); version shows `3.21 modern r<N> <hash>` ([PR #7](https://github.com/isnotnullable/quake2-modern/pull/7))
- Software renderer: true-colour (GL look) world, models, view weapon, sprites, particles, water, sky and translucency; multithreaded, CPU-topology-aware rendering; main thread on the fastest core; built-in profiler ([PR #3](https://github.com/isnotnullable/quake2-modern/pull/3)); fps numbers below
- Switching renderer during a game no longer stops with "Bad modeltype" ([PR #5](https://github.com/isnotnullable/quake2-modern/pull/5))
- HD/AI cinematics stay in sync with their audio when frames are skipped ([PR #9](https://github.com/isnotnullable/quake2-modern/pull/9))
- Software renderer, true colour: translucent edges no longer hide sprites behind them ([PR #14](https://github.com/isnotnullable/quake2-modern/pull/14)); true-colour particles drawn on the render threads and faster scaled HUD/menu art ([PR #15](https://github.com/isnotnullable/quake2-modern/pull/15))
- AI-upscaled textures, two video menu options (world graphics; menu and HUD art), off by default, made locally from the original pak files only with `tools/upscale-textures` and never stored here; 16:9 console background extended by AI instead of stretched; OpenGL renderer ([PR #6](https://github.com/isnotnullable/quake2-modern/pull/6)); text on menu and HUD art kept legible by a Scale4x hybrid ([PR #21](https://github.com/isnotnullable/quake2-modern/pull/21), small lettering [PR #24](https://github.com/isnotnullable/quake2-modern/pull/24)); fine grain the AI smoothed away restored, originals kept where it invents content ([PR #22](https://github.com/isnotnullable/quake2-modern/pull/22)); originals kept where the AI version reads worse ([PR #19](https://github.com/isnotnullable/quake2-modern/pull/19))
- Software true colour: glass is drawn unlit like GL, so what's behind it shows ([PR #23](https://github.com/isnotnullable/quake2-modern/pull/23))
- CI: macOS upload retried when GitHub's artifact service times out; one run per branch, macOS on `main` only ([PR #17](https://github.com/isnotnullable/quake2-modern/pull/17))
- Cinematics upscale script runs under Windows PowerShell 5.1 ([PR #18](https://github.com/isnotnullable/quake2-modern/pull/18))
- `test_background` keeps automated test runs from taking focus or the mouse; README renderer comparison ([PR #20](https://github.com/isnotnullable/quake2-modern/pull/20))
- Vulkan renderer `ref_vk` (Vulkan 1.1, Pascal GTX 10-series and newer): OpenGL's scene code on a Vulkan back end, the same look and features as OpenGL, including the AI-upscaled texture options; tested on six maps against OpenGL and on the owner's GTX 1080 Ti, where its timedemo is a little faster than OpenGL's (962 against 841 fps at 1440p) ([PR #13](https://github.com/isnotnullable/quake2-modern/pull/13))

## In progress

| Item | Where | Status |
|---|---|---|
| Uncapped frame rate (`vid_maxfps`, moves still at id's rate), one `vid_vsync` setting, fps counter | [PR #8](https://github.com/isnotnullable/quake2-modern/pull/8) | In review |
| AI-upscaled textures in the software renderer | not started | Same files and cvars as OpenGL and Vulkan (`ref_shared/r_upscaled.h`) |
| AI-upscaled textures: model skins darker along UV-island edges; seam and colour shift in the 16:9 console sides | not started | From the side-by-side review; fix is edge-padding islands before upscaling, and colour-matching the outpainted sides |
| Full settings menus | not started | Next |
| 16:9 console background: back to the GPU-sampled version (CPU sampling in PR #24 came out too dark, with a seam) | [PR #25](https://github.com/isnotnullable/quake2-modern/pull/25) | In review |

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
| v18 | less per-band overhead, main thread on the fastest core | 59.2 | 99.5 |
| v20 | SDL3 present (GPU scaling instead of GDI), GL-parity fixes | 66.1 | 123.1 |
| v22 | translucent edges no longer hide sprites ([PR #14](https://github.com/isnotnullable/quake2-modern/pull/14)) | 61.4 | 120.3 |
| v24 | true-colour particles on the render threads, faster HUD blits ([PR #15](https://github.com/isnotnullable/quake2-modern/pull/15)) | 68.7 | 123.2 |

| CPU setup (v17) | Filter on | Filter off |
|---|---|---|
| 8 cores, 8 threads | 43.3 | 87.9 |
| 8 cores, 16 threads (one die) | 49.2 | 93.5 |
| 32 cores, 64 threads (auto) | 52.9 | 86.2 |

### By core count (v18)

![Software renderer fps by thread count, 1440p and 1080p](docs/fps-by-threads.svg)

One render thread per physical core, pinned (`sw_threadaffinity 4`); raw numbers in [docs/fps-sweep-v18.csv](docs/fps-sweep-v18.csv) (v17: [docs/fps-sweep-v17.csv](docs/fps-sweep-v17.csv)).

| Threads | 1440p filter on | 1440p filter off | 1080p filter on | 1080p filter off |
|---|---|---|---|---|
| 1 | 13.7 | 51.6 | 22.8 | 79.0 |
| 2 | 21.0 | 63.7 | 33.0 | 84.4 |
| 4 | 33.9 | 83.9 | 50.8 | 127.3 |
| 6 | 40.8 | 93.1 | 63.9 | 132.0 |
| 8 | 45.6 | 95.9 | 67.5 | 135.0 |
| 12 | 50.0 | 93.7 | 74.7 | 118.5 |
| 16 | 52.7 | 94.1 | 78.7 | 123.9 |
| 24 | 52.4 | 91.6 | 81.4 | 122.5 |
| 32 | 56.1 | 89.7 | 80.5 | 116.4 |

- With the filter on, speed keeps rising up to about 16 to 32 cores; an 8-core CPU gets about 80% of the 32-core result.
- With the filter off, 6 to 8 cores are enough (96 fps at 1440p, 135 at 1080p). Past that, the single-threaded part of the frame (edge sorting, model setup, the game) is the limit.
- Unpinned with SMT (`sw_threadaffinity 1`, 32 threads on 64 logical CPUs) was faster than pinning one thread per core: 59.5 fps with the filter on and 100.2 with it off at 1440p.
- Pinning the main thread (`sw_maincore -1`, the default) gained about 4% over not pinning it (`-2`).

The charts are drawn by `scripts/fps_bars.py` and `scripts/fps_chart.py`.

## Planned, in this order

All rendering work comes first, then the other features.

1. ~~**Vulkan renderer**, compatible with Pascal-era (GTX 10-series) GPUs~~
   (done, [PR #13](https://github.com/isnotnullable/quake2-modern/pull/13)).
2. **Modern water reflections** in every renderer (software, OpenGL, Vulkan):
   one shared description in `ref_shared/r_reflect.h` (the water plane chosen
   each frame, the mirrored view and its clip plane), with OpenGL and software
   by the renderer work and Vulkan matching it; `r_reflect` stays off until
   all three match.
3. **SIMD intrinsics pass on the software renderer** (SSE2/AVX2 on x86 with
   runtime detection, NEON on ARM Macs), keeping the plain C path as the
   reference.
4. **Multiplayer**
   - Mod installer that downloads from each mod's original source, with a
     backup mirror, and shows dependencies and expansion-pack requirements.
     Starts with the top 10 mods. **⚠ review:** large and ongoing (mirrors,
     a curated list); possible scope creep.
   - Join friends through invite links.
   - Server browser.
   - Discord Rich Presence without the proprietary SDK.
   - Bots (optional, nice to have). Prefer existing Quake 2 bots (for
     example ACE bot, Eraser, Gladiator, 3rd Zigock) over writing new ones,
     offered as optional downloads through the mod installer. Check each
     one's licence and GPL compatibility before anything is bundled; a bot
     whose licence doesn't allow that is offered only as a separate download
     from its original source.
     - Research stretch goal: train bots by imitation learning from old
       recorded demos of mods being played.
   - **Per-player railgun trail colours** (for railgun/instagib matches).
     **⚠ review:** cosmetic only, but it needs an engine protocol extension,
     so it is scope to weigh.
     Each player picks a colour (`cl_railcolor`, with a menu option) and
     everyone sees each shooter's trail in that shooter's colour. Done in the
     engine only, with no game DLL (`gamex86`) change, so stock game DLLs and
     mods keep working:
     - The client sends its colour in its userinfo.
     - The engine's server relays every player's colour to clients that
       announce support for it, in an engine-owned extension message, so
       original clients never receive data they don't understand.
     - The client matches each `TE_RAILTRAIL` to its shooter (the trail
       starts at the shooter's gun, next to that player's entity) and draws
       it in that player's colour.
     - On stock or third-party servers, which don't relay colours, rail
       trails fall back to your own local `cl_railcolor` setting.
5. **Controller support**, with no aim assist beyond what the original game had.
6. **First-run setup** (find the game data, pick display and controls). Its
   first question is the **Pure Q2 / Modern** choice below.
   - **"Pure Q2" / "Modern" preset.** One master toggle, also in the settings
     menus. **Pure Q2** turns off every optional modern feature (true colour
     and texture filtering, AI-upscaled art, HD/AI cinematics, objective
     compass, rail trail colours and the like) for the original experience.
     **Modern** turns on the recommended set. Either way, each option can
     still be changed on its own afterwards. Per the [scope rule](#scope-rule),
     every feature must be optional and covered by this switch; anything that
     can't be turned off this way doesn't ship.
7. **Quality of life**
   - Uncapped framerate (in progress, PR #8)
   - Multiple quicksave slots
   - Subtitles. **⚠ review (minor):** adds on-screen text for audio; fine as
     an accessibility option if it only transcribes what is said.
   - Colorblind-friendly HUD options
   - Objective compass: off by default, single player and co-op only, never
     available in deathmatch.
8. **macOS build**, tested in CI only.

## Backlog (not soon)

- **Stretch goal: native-resolution generative upscale of the cinematics**
  (1440p/4K), beyond today's AI-upscaled videos. Made locally like them, and
  never stored here.
  - The original frames are the structure anchor (img2img or ControlNet at
    low strength), so composition, motion and timing stay id's.
  - Style references only from copyright-safe sources: the engine's own
    renders of the player's game data, NASA public-domain imagery (space,
    planets, launch hardware), CC0 libraries (Poly Haven, ambientCG), and the
    owner's own photos.
  - Not used as references: the remaster's HD videos, other games, films,
    fan art, or any image whose licence isn't clear.
  - The generative model's own licence and training data are checked too.
  - Off in "Pure Q2", and the classic and current AI videos stay selectable.

- **64-bit Windows build with a 32-bit mod compatibility layer.** Run legacy
  32-bit `gamex86.dll` mods inside an embedded x86-32 emulator in the 64-bit
  engine: the mod's memory is mapped into the low 4 GB, and the game/engine
  API calls are thunked across the 32/64-bit boundary.
  - The emulator is **bridge32**: a separate, reusable library in its own
    repository (`bridge32`), under
    a permissive licence (MIT or zlib), written without any GPL-derived code,
    so it can be used in other projects and isn't tied to this GPL one.
  - Until this lands, the Windows build stays 32-bit so every existing mod works.
