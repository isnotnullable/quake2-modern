# Roadmap

This file is kept current: every pull request that changes the state of an item
also updates this file.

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

## In progress

| Item | Where | Status |
|---|---|---|
| Software renderer: true-colour world, models and view weapon; multithreaded, CPU-topology-aware rendering; built-in profiler | [PR #3](https://github.com/isnotnullable/quake2-modern/pull/3) | In review |
| Sound output device selection; quit screen accepts Enter | `sound-device` branch (on top of SDL3) | Built, no PR yet |
| Full settings menus | not started | Next after sound device |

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

- Modern water reflections in every renderer (software, OpenGL, Vulkan).
