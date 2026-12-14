# Roadmap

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

## In progress

- SDL3 platform layer (PR #2)
- HD and AI-upscaled cinematics, with the classic videos still selectable (PR #1)
- Software renderer: true-colour output, multithreading and profiling (PR #3)
- Sound output device selection, and full settings menus (Enter confirms quit)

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
