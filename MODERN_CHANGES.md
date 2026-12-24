# Quake 2 (3.21) modern: what changed

This tree is id Software's 3.21 GPL source release with a modern platform
layer (SDL3: Windows, macOS, Linux), widescreen and borderless display,
high-resolution UI, a faster software renderer, sound fixes, and optional
HD/AI-upscaled cinematics. The original look, feel and gameplay are kept: every
new behaviour that changes how the game looks or plays is an option, and the
classic behaviour is still available.

This is the project's one living document. Every pull request updates it in
the same change, and checks README.md, this file and every other .md file for
stale text. [README.md](README.md) is the front page (what this is, where it
stands, how to get it), and [docs/DETAILS.md](docs/DETAILS.md) the guide to
building, every feature's settings and the tools; both link here for the full
story.

It reads in four parts:

1. **Where it's going and where it is:** the [scope rule](#scope-rule) that
   decides what gets in, the [status](#status) (done, in progress, open pull
   requests) and the [plan](#plan) for what's left.
2. **What changed, by topic:** the design notes behind every change, from
   [Building](#building) to [Hosting a multiplayer game](#hosting-a-multiplayer-game),
   with measurements.
3. **Reference:** every [new and changed cvar](#new-and-changed-cvars) and the
   [known limitations](#known-limitations).
4. **How it got here:** [project activity](#project-activity) (what got done
   with the owner giving feedback and what the AI did left alone), the
   [history](#history) by pull request and the per-commit
   [changelog](#changelog).

## Contents

**Where it's going and where it is**

1. [Scope rule](#scope-rule)
2. [Status](#status): [at a glance](#at-a-glance), [done](#done), [in progress](#in-progress), [open pull requests](#open-pull-requests)
3. [Plan](#plan): [what's left, at a glance](#whats-left-at-a-glance), [planned, in order](#planned-in-this-order), [Discord integration](#discord-integration), [invite links](#invite-links-and-the-friend-download), [backlog](#backlog-not-soon)

**What changed, by topic**

4. [Building](#building) (with [real-world behaviour](#real-world-behaviour-not-undefined-behaviour))
5. [Base version: 3.21](#base-version-321)
6. [Platforms and 64-bit](#platforms-and-64-bit) (with [32-bit mods in a 64-bit engine](#32-bit-mods-in-a-64-bit-engine-bridge32))
7. [Display](#display)
8. [High-resolution UI](#high-resolution-ui)
9. [Renderer fixes](#renderer-fixes)
10. [Software renderer](#software-renderer) (with [performance](#software-renderer-performance))
11. [Vulkan renderer](#vulkan-renderer)
12. [Water reflections](#water-reflections)
13. [Cinematics](#cinematics)
14. [AI-upscaled textures](#ai-upscaled-textures)
15. [Sound](#sound)
16. [Input and modern defaults](#input-and-modern-defaults)
17. [Settings menus](#settings-menus)
18. [Modern game](#modern-game)
19. [Mod installer](#mod-installer)
20. [Hosting a multiplayer game](#hosting-a-multiplayer-game)

**Reference**

21. [New and changed cvars](#new-and-changed-cvars)
22. [Known limitations](#known-limitations)

**How it got here**

23. [Project activity](#project-activity): [with the owner and alone](#with-the-owner-and-alone), [the first day](#the-first-day)
24. [History](#history)
25. [Changelog](#changelog)

## Scope rule

**No gameplay changes and no scope creep.** This project modernizes how
Quake 2 runs and looks on today's PCs; it doesn't change how the game plays.
Any feature that risks changing gameplay (movement, weapons, damage, AI,
what the player knows or sees that the original didn't show) gets cut, even
if it's already in the plan. Items marked **Modern only** are kept, but only
in the Modern option: they are never on in "Pure Q2".

Gameplay changes that do make the cut never go into id's game code: they
live only in the separate **Modern** game DLL (see
[Pure and Modern game DLLs](#planned-in-this-order) in the plan). The stock
**Pure** game stays id's 3.21 game code, untouched. Client-only visual and
comfort options (renderers, filtering, AI art, cinematics, sound, input) stay
ordinary settings that work with either.

Ground rules for everything below:

- Keep the original Quake 2 look, feel and gameplay. New features are options,
  and the classic behaviour stays available.
- No game data in this repository (pak files, videos, music, maps, models).
  Players bring their own copy of the game.

## Status

### At a glance

| Area | Where it stands |
|---|---|
| Builds | Latest release [r527](https://github.com/isnotnullable/quake2-modern/releases/latest) (2026-12-24), the 64-bit Windows build with bridge32: 32-bit mods load by default and are kept to their own folder (PR #103), and mouse turning no longer depends on frame rate (PR #101); r521 (2026-12-22) was the first without the test tools a server could reach (PR #102); r513 (2026-12-19) had the fixes from the x64 regression (PR #97); r496 (2026-12-17) was the first 64-bit release and crashed on about one map load or save in three, and r490 before it was 32-bit. Q2 Modern is 64-bit (the owner's call, 2026-12-17), and bridge32 loads the old 32-bit mods. Engine only, published by `release.yml` (run by hand), which invite links point to. r490, r496 and r513 have the engine's test tools in them, and a server a player joins can reach them: `capture_cmd` runs a program on the player's PC, and `capture` and `bench_out` write files at any path. The release build leaves them out from r521 on (PR #102); local and CI builds keep them. CI builds every push to `main`: Windows 64-bit with bridge32 with both Visual Studio and MinGW (the release build is MinGW's), Windows 32-bit (MinGW, kept compiling, not shipped), macOS; the zips are under each run's Artifacts |
| Windows | Played and tested on the owner's PC (Threadripper 2990WX, GTX 1080 Ti) |
| Linux | Built and run in a virtual display (Mesa) only |
| macOS | Built in CI; never run on a real Mac |
| 64-bit only | Q2 Modern is 64-bit: x64 is the Windows build, and bridge32 is there only to load old binary-only 32-bit mod DLLs. The full regression of the x64 build passed on the owner's PC ([results](tools/regression/results/2026-12-19-2990wx.md), PR #97): software and Vulkan draw pixel-identical frames to the 32-bit build on all 20 demos, OpenGL within one colour level; the game code matches on every frame, native and bridged; three 64-bit bugs it found are fixed. Open: software is about 20% slower than 32-bit on the 2990WX |
| Renderers | Software, OpenGL and Vulkan all work. The goal is exactly zero differing pixels, Vulkan against OpenGL and software against OpenGL. Today software against OpenGL on demo1 is at 0.70 mean RGB difference out of 255, from 7.02, and OpenGL against Vulkan at 0.011; the next steps are open in PRs #93 and #94 ([Renderer fixes](#renderer-fixes)) |
| Software renderer speed | Multithreaded and SIMD; profiling continues ([plan item 3](#planned-in-this-order)) |
| AI art and cinematics | Done; made on the player's own PC with the tools |
| Settings menus, Pure Q2 / Modern preset, Modern game | Done; the first-run question is still to come |
| Mods in the 64-bit build | The rule: a mod whose source is under a compatible licence is built as native 64-bit by CI (id's Capture the Flag already is); a mod that exists only as an old 32-bit `gamex86.dll` runs through bridge32. bridge32 works on the owner's PC and ships in every release since r496 (pinned at its 1.0 candidate, PR #92, then at its PR #53, PR #103). Since PR #103 a mod that ships only `gamex86.dll` runs it by default (before, baseq2's native `game.dll` was found first and the mod silently ran as plain Quake 2), and a bridged mod can write only in its own folder and never a program file. Gloom runs bridged (PR #95); its native 64-bit port waits for the renderers to pass every test (the x64 regression passed, PR #97). Action Quake 2's original DLL is blocked on Winsock: the pinned bridge32 has it only as an optional add-on, which this build doesn't enable yet |
| Mod installer | Works; the mods' download links are still to fill in |
| Hosting without port forwarding | Tested against a mock router and a router with UPnP off; a router with UPnP on is still to test |
| Discord | Built and tested against a mock; not yet against the real Discord app |
| Invite links and the friend download | Built and tested against a mock (PR #91): `invite`, `q2modern://` links, the invite page, game data found on first run. Releases are out (r490, r496, r513, r521, then r527, the latest, which the page's download points to); the [invite page](https://isnotnullable.github.io/quake2-modern/) is live (GitHub Pages on since 2026-12-17); the Discord bot is not deployed yet |
| Controller support, server browser, bots | Not started |

### Done

Everything on `main` today, grouped by area. Within each group, roughly in the order it landed; the [History](#history) table and the [Changelog](#changelog) have the exact order.

**Foundation, platform and build**

- Public source repository
- SDL3 platform layer (Windows, macOS, Linux), 64-bit fixes, Windows/macOS CI ([PR #2](https://github.com/isnotnullable/quake2-modern/pull/2)); the macOS build compiles in CI on every push to `main` (files under the run's Artifacts) but hasn't been run on a real Mac
- Base version brought up to id's final 3.21 (all portable 3.20/3.21 fixes); version shows `3.21 modern r<N> <hash>` ([PR #7](https://github.com/isnotnullable/quake2-modern/pull/7))
- CI: macOS upload retried when GitHub's artifact service times out; one run per branch, macOS on `main` only ([PR #17](https://github.com/isnotnullable/quake2-modern/pull/17))
- Builds pin real-world behaviour instead of the C standard's "undefined behaviour": signed and pointer overflow wrap, no type-based alias analysis (pointer casts and union punning read the bytes), null checks kept, side-effect-free loops not assumed to end; GCC/Clang flags (MSVC has no working switch for signed overflow), bridge32 included; no fps change and pixel-identical frames ([PR #81](https://github.com/isnotnullable/quake2-modern/pull/81)); see [Real-world behaviour](#real-world-behaviour-not-undefined-behaviour)
- 32-bit `gamex86.dll` mods in a 64-bit engine through the bridge32 x86-32 emulator; experimental 64-bit Windows build (MinGW) in CI; `gamebench` command; on the owner's 2990WX the bridged game matches native frame for frame on base1, base2 and jail1 at 2.6x to 3.1x the game-code cost (about 0.2 ms a server frame) ([PR #65](https://github.com/isnotnullable/quake2-modern/pull/65)); see [32-bit mods in a 64-bit engine](#32-bit-mods-in-a-64-bit-engine-bridge32)
- Real mods through bridge32: Gloom 1.5a runs bridged; the original Action Quake 2 (TNG 2.81) DLL needs Winsock, which the bridge32 pinned then didn't have (a bridge32-side issue); `gamebench`'s player gets an `ip` key ([PR #95](https://github.com/isnotnullable/quake2-modern/pull/95))
- The 64-bit build fetches bridge32 at its latest `main` (PR #43, the 1.0 candidate) instead of its PR #17: bridged game code 27% to 42% faster in a cloud container (2.1x to 2.4x native, from 3.1x to 3.6x), same world every frame ([PR #92](https://github.com/isnotnullable/quake2-modern/pull/92))
- 64-bit only: x64 is the Windows build (Visual Studio x64 in CI next to MinGW; 32-bit kept compiling, not shipped); the full regression of the x64 build against the 32-bit one on the owner's PC: software and Vulkan pixel-identical on every frame of 20 demos, OpenGL within one colour level, game code matching on every frame native and bridged; three 64-bit bugs it found fixed (a crash on map load and save, saves failing when `game.dll` moved, game errors killing the process); 32-bit saves refused; `tools/regression` ([PR #97](https://github.com/isnotnullable/quake2-modern/pull/97), [results](tools/regression/results/2026-12-19-2990wx.md))
- Release builds leave out the engine's test tools (`capture` with its `capture_*` cvars, and the timedemo results file `bench_out`), which a server a player joined could use to run a program on the player's PC or write files at any path (r490, r496 and r513 had them); local and CI builds keep them (`-DQ2_TEST_TOOLS`), and `release.yml` checks they're gone; first release without them: r521 ([PR #102](https://github.com/isnotnullable/quake2-modern/pull/102))
- 32-bit mods load safely, from the code review of 2026-12-22 (issues 2 to 4): a mod folder with only `gamex86.dll` runs it through bridge32 by default instead of falling through to baseq2's native `game.dll`; a bridged mod writes only in its own game folder and never a program file, so it can't replace the engine or plant a library for it; a bridged mod's bad `num_edicts` or client pointer is a game error instead of a write past the engine's memory; bridge32 at its PR #53; the same world on every frame of base1, base2 and jail1, native and bridged, in a cloud container ([PR #103](https://github.com/isnotnullable/quake2-modern/pull/103))

**Display, UI, sound and input**

- Sharp UI scaling at high resolutions
- Uncapped frame rate: frames drawn at `vid_maxfps` (monitor refresh, no limit, or a number) while moves still go to the server at id's rate, so movement physics are unchanged; one `vid_vsync` setting (off, on, adaptive); `scr_showfps` counter ([PR #8](https://github.com/isnotnullable/quake2-modern/pull/8))
- Menu sound fix
- Sound output device selection in Options; Enter confirms the quit screen ([PR #4](https://github.com/isnotnullable/quake2-modern/pull/4))
- Modern defaults: WASD movement and mouselook
- Mouse turning the same at every frame rate: the fraction left after `sensitivity` is no longer dropped each frame ([PR #101](https://github.com/isnotnullable/quake2-modern/pull/101))

**Renderers**

- Software renderer crash fix
- Software renderer: true-colour (GL look) world, models, view weapon, sprites, particles, water, sky and translucency; multithreaded, CPU-topology-aware rendering; main thread on the fastest core; built-in profiler ([PR #3](https://github.com/isnotnullable/quake2-modern/pull/3)); fps numbers below
- Switching renderer during a game no longer stops with "Bad modeltype" ([PR #5](https://github.com/isnotnullable/quake2-modern/pull/5))
- Software renderer, true colour: translucent edges no longer hide sprites behind them ([PR #14](https://github.com/isnotnullable/quake2-modern/pull/14)); true-colour particles drawn on the render threads and faster scaled HUD/menu art ([PR #15](https://github.com/isnotnullable/quake2-modern/pull/15))
- Software true colour: glass is drawn unlit like GL, so what's behind it shows ([PR #23](https://github.com/isnotnullable/quake2-modern/pull/23)); translucent surfaces use their own texture instead of a 64x64 flowing one (an id bug), particles are the same size as GL's at every resolution, and the true-colour look holds under water ([PR #27](https://github.com/isnotnullable/quake2-modern/pull/27))
- Vulkan renderer `ref_vk` (Vulkan 1.1, Pascal GTX 10-series and newer): OpenGL's scene code on a Vulkan back end, the same look and features as OpenGL, including the AI-upscaled texture options; tested on six maps against OpenGL and on the owner's GTX 1080 Ti, where its timedemo first measured a little faster than OpenGL's (962 against 841 fps at 1440p); with timedemo frames no longer held to a whole millisecond ([PR #38](https://github.com/isnotnullable/quake2-modern/pull/38)) it is 960 against OpenGL's 1,621 ([PR #13](https://github.com/isnotnullable/quake2-modern/pull/13)); see [Vulkan renderer](#vulkan-renderer)
- Water reflections in OpenGL and Vulkan, off by default (`r_reflect 1`): one water level a frame mirrored, blended with a fresnel term; the two renderers match, also on the owner's GTX 1080 Ti ([PR #29](https://github.com/isnotnullable/quake2-modern/pull/29)); the software renderer's, same design, true colour only ([PR #31](https://github.com/isnotnullable/quake2-modern/pull/31)); shots of all three in [docs/DETAILS.md](docs/DETAILS.md#water-reflections) (first in the README, [PR #34](https://github.com/isnotnullable/quake2-modern/pull/34)); see [Water reflections](#water-reflections)

**AI-upscaled art and cinematics**

- Cinematics: correct aspect ratio and smoothing
- Cinematics menu option: classic videos, the remaster's HD videos from your own Steam install, or AI-upscaled videos made only from the original files ([PR #1](https://github.com/isnotnullable/quake2-modern/pull/1)); the AI videos are generated locally with `tools/upscale-cinematics` and never stored here
- HD/AI cinematics stay in sync with their audio when frames are skipped ([PR #9](https://github.com/isnotnullable/quake2-modern/pull/9))
- AI-upscaled textures, two video menu options (world graphics; menu and HUD art), off by default, made locally from the original pak files only with `tools/upscale-textures` and never stored here; 16:9 console background extended by AI instead of stretched; OpenGL renderer ([PR #6](https://github.com/isnotnullable/quake2-modern/pull/6)); text on menu and HUD art kept legible by a Scale4x hybrid ([PR #21](https://github.com/isnotnullable/quake2-modern/pull/21), small lettering [PR #24](https://github.com/isnotnullable/quake2-modern/pull/24)); fine grain the AI smoothed away restored, originals kept where it invents content ([PR #22](https://github.com/isnotnullable/quake2-modern/pull/22)); originals kept where the AI version reads worse ([PR #19](https://github.com/isnotnullable/quake2-modern/pull/19)); console background step back to GPU sampling ([PR #25](https://github.com/isnotnullable/quake2-modern/pull/25)); grit on plain surfaces and skin seams padded along their UV islands ([PR #37](https://github.com/isnotnullable/quake2-modern/pull/37)); 16:9 console sides mirrored from the original's own edge instead of painted, so there is no seam ([PR #47](https://github.com/isnotnullable/quake2-modern/pull/47)), then made of patches of its grain instead, so no mirror image shows ([PR #83](https://github.com/isnotnullable/quake2-modern/pull/83)); software renderer: walls near the camera at 2x in true colour ([PR #58](https://github.com/isnotnullable/quake2-modern/pull/58)) and model skins at 4x, menu and HUD art in true colour ([PR #67](https://github.com/isnotnullable/quake2-modern/pull/67)); menu and HUD lettering drawn smooth instead of Scale4x ([PR #61](https://github.com/isnotnullable/quake2-modern/pull/61)); lettering on walls and skins kept from the original ([PR #62](https://github.com/isnotnullable/quake2-modern/pull/62)); console font from the original glyphs with sharp outlines, signs with no AI, and the Video menu banner no longer white in OpenGL ([PR #64](https://github.com/isnotnullable/quake2-modern/pull/64)); tool options with previews, console background at desktop height, colour restored where the AI washes it out, and game-texture models per kind of art ([PR #75](https://github.com/isnotnullable/quake2-modern/pull/75)), run without Python by `q2onnx` ([PR #80](https://github.com/isnotnullable/quake2-modern/pull/80)); see [Examples](#examples)
- Cinematics upscale script runs under Windows PowerShell 5.1 ([PR #18](https://github.com/isnotnullable/quake2-modern/pull/18))
- AI cinematics at any output size (desktop resolution by default) ([PR #71](https://github.com/isnotnullable/quake2-modern/pull/71)), and a settings window with side-by-side previews for both AI upscalers, with deband and light sharpening on by default for the cinematics ([PR #73](https://github.com/isnotnullable/quake2-modern/pull/73)); see [HD and AI-upscaled videos](#hd-and-ai-upscaled-videos)

**Menus, the Modern game and multiplayer**

- Settings menus for every option, with a one-step Pure Q2 / Modern preset (`preset pure|modern`); one Video page for all three renderers; the Modern game (`modern/`, id's game code untouched in `baseq2`) with the objective compass; per-player railgun colours; subtitles made locally with `tools/subtitles`; the mod installer (downloads checked by SHA-256; the mods' links still to fill in) with id's Capture the Flag code built in; a smooth menu logo; a start server page that lists every map by kind; first PC-test fixes ([PR #49](https://github.com/isnotnullable/quake2-modern/pull/49)); see [Settings menus](#settings-menus), [Modern game](#modern-game) and [Mod installer](#mod-installer)
- Discord Rich Presence, Join and Ask to Join, off by default (`cl_discord`), with no Discord SDK linked: the engine speaks Discord's local IPC protocol itself; tested against a mock of the Discord app in CI, not yet against the real app ([PR #48](https://github.com/isnotnullable/quake2-modern/pull/48)); see [Discord integration](#discord-integration)
- Invite links and the friend download: `invite` copies a link to the game (`https://isnotnullable.github.io/quake2-modern/join/#<ip:port>`); the page offers "Open in Q2 Modern" (the `q2modern://` link the game registers, `cl_links`), the Windows download and `connect` as a fallback; a link clicked while the game runs joins in that copy; on first run the game finds the player's own Quake 2 (Steam libraries, GOG, common folders) or asks for the folder, and never ships game data (`gamedata`); `cl_discord 3` puts "Join game" and "Get Q2 Modern" buttons on the Discord profile; the site is published by `pages.yml` and the zip by `release.yml`; a public Discord bot (`/q2 invite`, `/q2 get`) for Cloudflare Workers in `tools/discord-bot`, to be deployed by the owner; tested against a mock in CI ([PR #91](https://github.com/isnotnullable/quake2-modern/pull/91)); see [Invite links and the friend download](#invite-links-and-the-friend-download)
- Hosting without port forwarding: a game for more than one player asks the router to open its UDP port (UPnP IGD, then NAT-PMP) and says in plain words where others can join, or what to do when the router can't help; `net_upnp`, an "open router port" start-server option and `portmap`; tested against a mock router in eight cases and on the owner's Xfinity gateway with UPnP off; a real router with UPnP on is still to test ([PR #68](https://github.com/isnotnullable/quake2-modern/pull/68)); see [Hosting a multiplayer game](#hosting-a-multiplayer-game)

**Tools, tests and benchmarks**

- Scripted test scenes for comparing the renderers (`tools/scenes`), with the `setviewpos` and `hurt` cheats and `wait N` ([PR #27](https://github.com/isnotnullable/quake2-modern/pull/27)); `waitready`, so the scenes time the same in every renderer ([PR #28](https://github.com/isnotnullable/quake2-modern/pull/28)); every frame drawn under `fixedtime`, so screenshots show the scripted moment on fast GPUs ([PR #30](https://github.com/isnotnullable/quake2-modern/pull/30))
- `test_background` keeps automated test runs from taking focus or the mouse; README renderer comparison ([PR #20](https://github.com/isnotnullable/quake2-modern/pull/20))
- Benchmark mode for other machines: `tools/benchmark/benchmark.bat` runs every renderer through a timedemo and writes a results file (system, fps, every frame's time, nothing personal), `-Upload` opens a pull request with it, `charts.py` draws the charts ([PR #33](https://github.com/isnotnullable/quake2-modern/pull/33), fixes from the first Windows runs in [PR #36](https://github.com/isnotnullable/quake2-modern/pull/36) and [PR #38](https://github.com/isnotnullable/quake2-modern/pull/38), each frame split into view, present and threaded work in [PR #43](https://github.com/isnotnullable/quake2-modern/pull/43)); see [Other machines](#other-machines), with the first results (2990WX, GTX 1080 Ti)
- Renderer test suite (`tools/rendertest`): `capture` plays a demo frame-exactly at 100 frames of game time a second with seeded effects and reads every frame back, `rtcompare` scores every frame's RGB difference between the renderers as they play, 20 demos (single player and multiplayer), a report with charts and worst frames; it found and fixed a software-renderer thread race on models at the right screen edge ([PR #66](https://github.com/isnotnullable/quake2-modern/pull/66))

### In progress

| Item | Where | Status |
|---|---|---|
| Software renderer about 20% slower in the 64-bit build | [regression results](tools/regression/results/2026-12-19-2990wx.md) | On the 2990WX: demo1 227 against 288 fps, stress 185 against 237, whatever the SIMD level or thread count (both builds run 32 threads and see 64 CPUs). Next: profile both builds with `sw_profile` |
| Native 64-bit mods from source, Gloom first | not on `main` | On hold until the renderers pass every test (the x64 regression passed, PR #97). A first pass at Gloom's 64-bit port is saved on a branch (its startup crash, a Gloom variable named `login` clashing with a system function, is fixed); the rest is to do, then a frame-by-frame check against the 32-bit original and a mod installer entry for Gloom's maps and data |
| Renderer test suite: 20 demos, frame by frame, software, OpenGL and Vulkan | [tools/rendertest](tools/rendertest), [first full run](tools/rendertest/results/2026-12-16-gtx1080ti/report.md), [long-demo rerun](tools/rendertest/results/2026-12-16-long-53d11b5/report.md), [Renderer fixes](#renderer-fixes) | Suite merged (PR #66). On the owner's PC (GTX 1080 Ti): OpenGL against Vulkan 0.006 to 0.027 mean RGB difference out of 255 on all 20 demos; software against them 1.51 to 4.30 in the first run, 0.66 to 1.26 on the five long demos after PRs #77 to #79, and demo1 0.70 (from 7.02). Vulkan now draws every frame of the longest demos (PR #85). Software is pixel-identical on Windows and Linux (PRs #86 and #89). Open: q2dm7_b100d_skyline in software on the PC with PR #89; the last frame of q2dm2_naymlis_randy disagrees on game time; the soft-vs-GPU causes left are listed under [Renderer fixes](#renderer-fixes). Goal: exactly zero differing pixels, Vulkan against OpenGL and software against OpenGL. Next steps in open PRs: #94 draws particles the same way in OpenGL and Vulkan (demo1 OpenGL-Vulkan 0.042 to 0.002 in the cloud), #93 measures how the GPU rounds (`gl_measure`) so software can match it exactly |
| AI-upscaled textures: the 16:9 console step can hit Windows' GPU driver timeout on slower GPUs | not started | Rerun the step if it happens, or raise Windows' `TdrDelay`; CPU sampling was tried and made worse sides |
| Profiling round, software renderer against OpenGL | [Plan](#plan) item 3 | demo1 on the 2990WX done: the sky and translucent surfaces now use every thread (PRs #40, #41). Model triangle setup now runs on every thread (PR #52); SIMD pass under way (PRs #53, #54: demo1 80.5 to 89.3 fps on the 2990WX); the threads' batch hand-off reworked (PR #56: stress demo 83.8 to 94.6 fps on the 2990WX); SSE4.1 fill and model skins for Zen+ and Bulldozer (PR #57: about 11% on the 2990WX). Next: the rest of the main thread's own work (edge scan; about 4 ms a frame on 32 threads before PR #52), thread scaling on the 2990WX, and the 32-player stress demo, which now runs in the benchmark (PR #50) |
| Mod installer: each mod's download link, archive mirror and checksum | [Plan](#plan) item 5 | Engine, menus and list done (PR #49); the links are checked and added on the owner's PC with `tools/mods/hash_mod.py`. Sources checked in PR #95: AQ2:TNG has plain direct downloads on SourceForge (`aq2-tng`); Gloom's original 1.3 is only behind bot checks or browser-only buttons (moddb, gamepressure, gamefront), but its GPLv3 source and the community's map and data collection are a plain git download (`QuakeMM/q2-gloom` on GitHub; the maps keep their authors' own terms, mostly "free to redistribute unmodified, not for profit") |
| First-run question: Pure Q2 or Modern | not started | The preset is in (PR #49); the first start should ask |
| Invite links: Discord bot | [tools/discord-bot](tools/discord-bot), [Invite links](#invite-links-and-the-friend-download) | Built and tested (PR #91): `/q2 invite` and `/q2 get` on Cloudflare Workers' free plan. Next: the owner deploys it and makes it public (steps in its README) |
| Discord: check against the real Discord app | [step 0](#discord-integration) | Built and tested against a mock (PR #48); the application "q2-modern" is registered and its id is the default (PR #82). Next: the owner checks presence, Join and Ask to Join with a second account |

### Open pull requests

These are not on `main` yet. Each one updates this file when it merges.

- [PR #94](https://github.com/isnotnullable/quake2-modern/pull/94): particles drawn the same way in OpenGL and Vulkan, the first step to zero differing pixels between them
- [PR #93](https://github.com/isnotnullable/quake2-modern/pull/93): OpenGL `gl_measure`, how the GPU rounds, the first step to software frames with zero differing pixels against OpenGL
- [PR #42](https://github.com/isnotnullable/quake2-modern/pull/42) (draft): render tests, deterministic demo screenshots and stress-test demos. Most of it has since landed another way: the renderer test suite ([PR #66](https://github.com/isnotnullable/quake2-modern/pull/66)) and the stress demo in the benchmark ([PR #50](https://github.com/isnotnullable/quake2-modern/pull/50))

## Plan

### What's left, at a glance

| # | Item | State |
|---|---|---|
| 1 | Vulkan renderer | Done |
| 2 | Water reflections in every renderer | Done |
| 3 | Profiling round on the software renderer, OpenGL as the baseline | Under way: the main thread's own work (edge scan) is next |
| 4 | SIMD pass on the software renderer | SSE2, SSE4.1 and AVX2 done for the hottest loops; NEON for ARM Macs not started |
| 5 | Multiplayer | Done: mod installer (links still to fill in), hosting without port forwarding, Discord (real-app check still to do), invite links (the Discord bot still to deploy), railgun colours. Not started: server browser, bots |
| 6 | Controller support | Not started |
| 7 | First-run setup, opening with the Pure Q2 / Modern question | The preset and the Modern game are done; first-run setup not started |
| 8 | Quality of life | Done: uncapped frame rate, subtitles, objective compass. Not started: quicksave slots, colourblind-friendly HUD |
| 9 | macOS build, tested in CI only | Builds in CI |
| | Pixel-identical renderers, exactly zero differing pixels (the goal of the [renderer test suite](#renderer-fixes)) | Under way: PRs #93 and #94 open |
| | 64-bit only: x64 is the Windows build, bridge32 only for binary-only 32-bit mods | Done: released (r496, then r513 with the regression's fixes, now r527), full regression passed and its bugs fixed (PR #97); software speed on x64 still to match 32-bit |
| | Mods with source built native 64-bit by CI, Gloom first | On hold until the renderers pass every test (the x64 regression passed, PR #97) |
| | Fixes from the 2026-12-22 code review | Issue 1 (test tools a server could reach) in PR #102, released in r521; issues 2 to 4 (32-bit mods load by default, bridged mods kept to their own folder, bad edict counts) in PR #103, released in r527; issue 5 (mouse turning and frame rate) in PR #101, released in r527 |
| | [Backlog](#backlog-not-soon): generative upscale of the cinematics | Not soon |

### Planned, in this order

All rendering work comes first, then the other features.

1. ~~**Vulkan renderer**, compatible with Pascal-era (GTX 10-series) GPUs~~
   (done, [PR #13](https://github.com/isnotnullable/quake2-modern/pull/13)).
2. ~~**Modern water reflections** in every renderer (software, OpenGL,
   Vulkan)~~ (done: OpenGL and Vulkan in
   [PR #29](https://github.com/isnotnullable/quake2-modern/pull/29), software in
   [PR #31](https://github.com/isnotnullable/quake2-modern/pull/31); see
   [Water reflections](#water-reflections)). `r_reflect` stays off by default.
3. **Profiling round on the feature-complete renderers**, with OpenGL as the
   baseline: run demo1 and the busy multiplayer stress-test demo in each
   renderer with `tools/benchmark`, which records every frame's time, and
   index each frame's fps to OpenGL's on the same frame (software/OpenGL and
   Vulkan/OpenGL per frame; `charts.py` draws it). Run on the owner's
   machines, including a Ryzen 7 with an RX 7800 XT and a Bulldozer with an
   RX 480. OpenGL and Vulkan get no further optimization; the numbers guide
   the software renderer's next step.
   - First run (2990WX, GTX 1080 Ti, 2560x1440, demo1): software 69 fps,
     OpenGL 1,570, Vulkan 1,047. Software's slowest stretch, frames 600-650
     (explosions over base1's outdoor water), took 1.8x its median frame:
     translucent models and translucent polygons were drawn on one thread.
     Both now use every thread
     ([PR #40](https://github.com/isnotnullable/quake2-modern/pull/40)),
     which gave 2% on the 2990WX but left that stretch slow. Timing each
     stage showed the real cause: the sky was drawn by the main thread
     alone. It now goes to every thread
     ([PR #41](https://github.com/isnotnullable/quake2-modern/pull/41)):
     on the 2990WX that stretch went from 23.8 to 16.0 ms a frame, the
     99th-percentile frame from 34 to 19.5 ms, and the average from 71 to
     75 fps.
   - Where a software frame goes on 32 threads (13.5 ms median, from the
     per-frame split in [PR #43](https://github.com/isnotnullable/quake2-modern/pull/43)):
     7.4 ms drawn by all threads together, 4.0 ms by the main thread alone
     (edge scan, model setup), 1.9 ms putting it on screen. OpenGL takes
     0.6 ms and Vulkan 1.05 ms a frame.
4. **SIMD intrinsics pass on the software renderer** (SSE2/AVX2 on x86 with
   runtime detection, so CPUs without AVX2 such as Bulldozer take the SSE2
   path, NEON on ARM Macs), keeping the plain C path as the
   reference.
   - The true-colour world span drawer, the largest single cost of a
     software frame, has SSE2 and AVX2 versions that give the C loop's
     pixels bit for bit
     ([PR #53](https://github.com/isnotnullable/quake2-modern/pull/53)).
     `sw_simd -1` (default) times each version at start-up and uses the
     fastest, so a CPU with slow AVX2 gathers (Zen 1 and Zen+) or none
     (Bulldozer) takes whichever is quicker there. In the cloud (Xeon,
     4 threads, 2560x1440, demo1) AVX2 cut the render time from 17.5 to
     12.9 ms a frame; SSE2 was no faster than C on that 64-bit build.
     The frame compose (true colour through the gamma tables) has an
     AVX2 version too, used with the AVX2 span drawer, and so has the
     surface-cache fill (each texel's colour times the lightmap) and
     opaque true-colour model skins
     ([PR #54](https://github.com/isnotnullable/quake2-modern/pull/54)).
   - On the 2990WX (Zen+, 32 threads, 2560x1440) the start-up timing
     picks SSE2 (C 313, SSE2 203, AVX2 238 us: Zen+ gathers are slow).
     With PRs #52 and #53, software went from 80.5 to 89.3 fps on demo1
     and from 75.3 to 82.7 on the 32-player stress demo (`sw_simd 0`
     against the default), up from 73 fps on demo1 before PR #52. The
     full benchmark of that build
     ([PR #55](https://github.com/isnotnullable/quake2-modern/pull/55)):
     software 89.4 fps on demo1 and 83.8 on the stress demo, OpenGL 952
     and 703, Vulkan 1,041 and 725. OpenGL on this PC lands at about 950
     or about 1,600 fps on demo1 from one run to the next with the same
     build and settings (NUMA placement or clocks), so its two results in
     the table differ by that, not by a change.
   - Thread wake-ups: the threaded work took 6.4 ms of the 9.3 ms render
     on the 2990WX, spread over about 12 batches a frame.
     [PR #56](https://github.com/isnotnullable/quake2-modern/pull/56)
     tried letting render threads spin between batches instead of
     sleeping (`sw_threadspin`). On the 2990WX (3 runs each) spinning
     did not help: 0, 50 and 300 us gave 89.6, 89.8 and 88.4 fps on
     demo1 and 94.6, 93.1 and 90.5 on the stress demo, so the default is
     0 (sleep at once). What did help is the rest of that change: the
     main thread now spins for a batch's end instead of sleeping on a
     semaphore, and the shared counters sit on cache lines of their own,
     which took the stress demo from 83.8 to 94.6 fps (demo1 unchanged).
     A first version, which spun with locked reads on a line shared with
     the job counter, cost 20%.
   - SSE4.1 versions of the surface-cache fill and model skins (four
     pixels a step, plain loads instead of gathers) for CPUs whose timing
     picks SSE2: Zen 1, Zen+ and Bulldozer
     ([PR #57](https://github.com/isnotnullable/quake2-modern/pull/57)).
     On the 2990WX (3 runs each, on a build that still had the slow
     spinning, so compare within the row): C, SSE2 + SSE4.1 and AVX2 gave
     64.2, 72.0 and 70.0 fps on demo1 and 67.6, 74.9 and 74.8 on the
     stress demo. The default picks SSE2 + SSE4.1 there. Next: the main
     thread's serial work (edge scan) and the frame compose.
5. **Multiplayer**
   - Mod installer that downloads from each mod's original source, with a
     backup mirror, and shows dependencies and expansion-pack requirements.
     Starts with the top 10 mods. **Modern only.**
     Engine side done in
     [PR #49](https://github.com/isnotnullable/quake2-modern/pull/49), see
     [Mod installer](#mod-installer), and Capture the Flag's game code is
     built with the game. Backup mirrors are public archive copies (the
     owner's call). Still to do: each mod's links, mirror and checksums in
     `mods/modlist.txt`, checked on the owner's PC with
     `tools/mods/hash_mod.py` (archive hosts are not reachable from the
     cloud sessions; SourceForge is, and AQ2:TNG's 2.81 game library and
     client pak there were checked, but Action Quake 2 also needs its 1.52
     base files). Nothing is hosted by this
     project unless a mod's licence allows it. Old self-extracting `.exe`
     installers are not run: such a mod is installed only if a plain archive
     of it exists.
     Mods with source under a compatible licence are built as native
     64-bit game libraries by CI; binary-only 32-bit mods run through
     bridge32 (the owner's rule; Gloom's native port first, once the
     renderers pass every test; the x64 regression passed in PR #97).
     First list (confirmed by the owner): id's Capture the Flag, Rocket
     Arena 2, Action Quake 2 (AQ2:TNG), Lithium II, Weapons Factory, Gloom,
     Jailbreak, Dday: Normandy, Zaero (single player), Chaos Deathmatch.
     Chaos Deathmatch replaced Digital Paint: Paintball 2, a standalone game
     whose Windows release is an installer `.exe` only (the owner's call).
   - Join friends through invite links: built
     ([PR #91](https://github.com/isnotnullable/quake2-modern/pull/91)); a
     Discord bot built, still to deploy. See
     [Invite links and the friend download](#invite-links-and-the-friend-download).
   - Hosting without port forwarding: the game asks the router to open
     the server's port (UPnP IGD, NAT-PMP) and says where others can join
     (done, [PR #68](https://github.com/isnotnullable/quake2-modern/pull/68)).
     Later, maybe: NAT hole punching through the Discord integration for
     routers that refuse, and a relay as the last resort.
   - Server browser.
   - Discord Rich Presence, Ask to Join and join from Discord, without any
     proprietary SDK: the engine speaks Discord's local IPC protocol itself.
     **Modern only**, opt-in. Detailed plan in
     [Discord integration](#discord-integration)
     below; Rich Presence and Join are built, waiting for a test against the
     real Discord app.
   - Bots (optional, nice to have). Prefer existing Quake 2 bots (for
     example ACE bot, Eraser, Gladiator, 3rd Zigock) over writing new ones,
     offered as optional downloads through the mod installer. Check each
     one's licence and GPL compatibility before anything is bundled; a bot
     whose licence doesn't allow that is offered only as a separate download
     from its original source.
     - Research stretch goal: train bots by imitation learning from old
       recorded demos of mods being played.
   - **Per-player railgun trail colours** (for railgun/instagib matches).
     **Modern only.** Done in
     [PR #49](https://github.com/isnotnullable/quake2-modern/pull/49), see
     [Railgun trail colours](#railgun-trail-colours-cl_railcolor).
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
     - Rejected: restyling the rail trail in Quake 4's look. The owner
       turned it down; the trail keeps id's shape, and only its colour is
       an option.
6. **Controller support**, with no aim assist beyond what the original game had.
7. **First-run setup** (find the game data, pick display and controls). Its
   first question is the **Pure Q2 / Modern** choice below.
   - **"Pure Q2" / "Modern" preset.** One master toggle, also in the settings
     menus (the menu side is done, see [Settings menus](#settings-menus)). **Pure Q2** turns off every optional modern feature (true colour
     and texture filtering, AI-upscaled art, HD/AI cinematics, objective
     compass, rail trail colours and the like) for the original experience.
     **Modern** turns on the recommended set. Either way, each option can
     still be changed on its own afterwards. Per the [scope rule](#scope-rule),
     every feature must be optional and covered by this switch; anything that
     can't be turned off this way doesn't ship.
   - **Pure and Modern game DLLs (gameplay hot-swap).** Two game DLLs side
     by side:
     - **Pure**: id's stock 3.21 game code (`baseq2`), untouched. The
       default, and what "Pure Q2" selects.
     - **Modern**: a separate game directory, loaded like a mod through the
       `game` cvar, holding every opt-in gameplay extra (the objective
       compass and any future feature that affects play). It is built from
       the same 3.21 game source plus those extras, so with every extra off
       it plays like Pure.
     - Switched from the menu (and by the Pure Q2 / Modern preset); the
       change takes effect when a game is next started or loaded (the
       `game` cvar is latched; a level change inside a game keeps the game
       code). In multiplayer the server's choice applies, as with any mod.
       Built as `game_modern` into `modern/` (see [Modern game](#modern-game));
       the menu row appears once that folder holds its game library.
     - Save games belong to their game directory, so a Pure save loads in
       Pure and a Modern save in Modern.
     - Client-only visual and comfort options stay cvars that work with
       either DLL; only gameplay changes may live in the Modern DLL.
8. **Quality of life**
   - Uncapped framerate (done, PR #8)
   - Multiple quicksave slots
   - Subtitles: transcribe what is said, nothing more. **Modern only.**
     Done in [PR #49](https://github.com/isnotnullable/quake2-modern/pull/49):
     see [Subtitles](#subtitles-cl_subtitles).
   - Colorblind-friendly HUD options
   - Objective compass: off by default, single player and co-op only, never
     available in deathmatch. Lives in the Modern game DLL. Points at the
     nearest exit to a level not yet visited (see [Modern game](#modern-game)).
9. **macOS build**, tested in CI only.

### Discord integration

Part of plan item 5 (multiplayer), approved by the owner on 2026-12-15.
**Steps 1 and 2 are built** ([PR #48](https://github.com/isnotnullable/quake2-modern/pull/48))
and tested against a stand-in for the Discord app (`tools/discord-mock`);
the project's Discord application, "q2-modern", is registered and is the
default (PR #82); step 0, the check against the real Discord app, waits for
the owner's test with a second account. It is the replacement for Steam friends: the engine is
GPLv2 and can't link Steamworks, and, as checked below, it can't link
Discord's SDKs either, so it talks to the Discord app the same way those SDKs
do, over Discord's documented local IPC protocol, in code written for this
project.

**What players get**

- **Rich Presence** on their Discord profile: what they're doing (main menu,
  single player, deathmatch or co-op when hosting, multiplayer on someone
  else's server, a demo or a cinematic), the map's title and file name
  (`Outer Base (base1)`), skill in single player, players in the server
  against its maximum, and time played on this map. Text only: no map
  screenshots or other art from id's game data is uploaded to Discord.
- **Join from Discord**: in a multiplayer game, friends see a Join button on
  the player's profile and in chat. Clicking it starts the game if it isn't
  running (Windows and Linux) and connects to the same server.
- **Ask to Join**: someone who isn't allowed to join directly sends a
  request; the player in the game sees it on screen and answers with the
  `discord_accept` / `discord_decline` commands (bindable; the keys bound to
  them are named on screen); it times out after 30 seconds.
- **Invites**: sent from Discord's own app (the "+" button in a chat, "Invite
  to join"), which works once Rich Presence carries a party and a join
  secret. There is **no in-game friends list**: reading a user's friends
  needs Discord's OAuth relationship scope, which Discord grants only to
  approved apps, or the proprietary Social SDK. This is the one real gap
  against Steam friends.

**Licence check (December 2026, from Discord's current docs and terms)**

| Option | Licence | Usable here |
|---|---|---|
| Discord Social SDK (current) | Proprietary. The [Social SDK Terms](https://support-dev.discord.com/hc/en-us/articles/30225844245271-Discord-Social-SDK-Terms) grant only a revocable licence to ship it "as integrated" in your app, forbid copying, modifying or redistributing it, and assign derivative works to Discord | **No.** Linking it into the GPLv2 engine would ship a GPL work whose parts can't be released under the GPL; the GPL's system-library exception doesn't cover it |
| Discord Game SDK (legacy) | Proprietary binary; Discord has moved it to [legacy status, no longer maintained](https://support-dev.discord.com/hc/en-us/articles/30125671534359-Migrating-from-the-Legacy-Game-SDK-to-the-Discord-Social-SDK) | **No**, same reason, and unmaintained |
| [discord-rpc](https://github.com/discord/discord-rpc) | MIT (GPL-compatible), deprecated by Discord in favour of the Game SDK | Legally yes, but it's C++ with a bundled JSON library and unmaintained; not worth the dependency |
| Our own IPC client, written from [Discord's RPC documentation](https://docs.discord.com/developers/topics/rpc) | GPLv2, this repository | **Yes. The plan.** About 600 lines of C, no third-party code, nothing proprietary linked or shipped |

Talking to the Discord app over its local socket is a protocol, not a
library, so nothing of Discord's ends up in the binary. The one Discord
agreement involved is the owner accepting Discord's Developer Terms when
registering the application (below); that binds the app's owner, not the GPL
code, and forks can register their own.

**How it works**

- **Transport.** Windows: the named pipe `\\?\pipe\discord-ipc-0` to `-9`.
  Linux and macOS: the Unix socket `discord-ipc-0` to `-9` in
  `$XDG_RUNTIME_DIR`, `$TMPDIR`, `$TMP`, `$TEMP` or `/tmp`, plus the Flatpak
  and Snap paths (`app/com.discordapp.Discord/`, `snap.discord/`) on Linux.
  Each message is an 8-byte header (opcode and length, little-endian 32-bit)
  and a JSON body; opcodes are handshake, frame, close, ping and pong.
- **Handshake.** `{"v":1,"client_id":"<application id>"}`; Discord answers
  `READY`. Then `SUBSCRIBE` to `ACTIVITY_JOIN`, `ACTIVITY_JOIN_REQUEST`, and
  `SET_ACTIVITY` whenever the presence changes.
- **Authorization.** Discord's RPC page says every command needs an OAuth
  `AUTHORIZE`/`AUTHENTICATE` step and that RPC is limited to approved apps.
  In practice the Discord app has always accepted `SET_ACTIVITY`, the
  activity subscriptions and the join replies from an unauthenticated IPC
  connection: that is what discord-rpc did, and open-source games still build on it
  (for example a [co-op port's presence and Ask to Join](https://github.com/reaffirmed/goldeneye-coop/pull/6),
  October 2026, so far tested only against a mock). This is undocumented and the biggest risk; step 0 below
  checks it against the real Discord app before anything else is written. If
  Discord ever closes it, the feature turns itself off and the game is
  unaffected. No OAuth flow, tokens or user data are ever requested.
- **Join secret.** `q2m1:<host>:<port>`: the server's public address only,
  never a password. A password-protected server asks for the password as it
  does today. Party id is a hash of the address, so everyone on the same
  server shows up in the same party; party size comes from the
  `CS_PLAYERSKINS` configstrings and the maximum from `CS_MAXCLIENTS`.
- **Which address.** For a remote server, the address the client connected
  to. For a listen server (the player hosting), there is no reliable way to
  know the public address, so Join is offered only when
  `cl_discord_address` is set (for example to the forwarded `ip:port`) or
  when the server's address is already public; a LAN-only address
  (`192.168.x`, `10.x`, `172.16-31.x`, loopback) is never advertised.
  Single player and demos never carry a join secret.
- **Launching from Discord.** When Join is enabled, the game registers the
  `discord-<application id>` URL scheme for the current user, pointing at its
  own executable: `HKCU\Software\Classes` on Windows, a
  `x-scheme-handler` `.desktop` entry on Linux. Turning Join off removes it.
  macOS isn't registered (the game isn't an app bundle), so there Join only
  works while the game is running. On a cold start Discord delivers the
  `ACTIVITY_JOIN` event once the game connects, and the game runs
  `connect <host>:<port>`.
- **Fails silently.** No Discord running, a refused handshake or a closed
  pipe all just turn the feature dormant: no console messages except with
  `developer 1`, no dialogs, no delays. The game retries the connection with
  a backoff (15 s, doubling to 2 min). All I/O is non-blocking and polled
  once a frame on the main thread; presence is sent only when something
  changed, at most once every 5 s (Discord allows 5 updates in 20 s).
- **Where the code is.** `client/discord_rpc.c` (frames, the small JSON
  reader and writer, activity messages, join secrets; no engine code),
  `sdl/discord_ipc.c` (the pipe or socket, and the URL-scheme
  registration) and `client/cl_discord.c` (presence, join, the request on
  screen, the cvars and commands). Client only: no server, game DLL or network protocol
  change, so it works on any server, stock or modded, and stock clients are
  unaffected. The dedicated server doesn't build it.

**Settings (Modern only)**

| cvar | default | meaning |
|---|---|---|
| `cl_discord` | 0 | 0 off, 1 Rich Presence only, 2 Rich Presence and Join / Ask to Join, 3 Rich Presence with "Join game" and "Get Q2 Modern" buttons ([invite links](#invite-links-and-the-friend-download)) |
| `cl_discord_appid` | `1582584593607819356` | the Discord application id: the project's "q2-modern" application, registered 2026-12-16. Not saved to `config.cfg` (so a new default always applies); forks set their own in `autoexec.cfg`. Empty turns everything off |
| `cl_discord_address` | "" | public `ip:port` to advertise when hosting |

Commands: `discord_accept`, `discord_decline` (answer the oldest Ask to
Join request), `discord_status` (connection state and the last presence
sent). With `developer 1` the connection's progress is printed.

Off by default and always off in **Pure Q2**. The **Modern** preset turns on
Rich Presence (`cl_discord 1`) but not Join, since Join shares the server's
address with whoever clicks it. In the menus: Options > interface >
Discord (off / what I play / and Join / Join link). Discord shows Rich Presence
publicly on the profile, which the menu row's help line says.

**Steps, each its own pull request**

0. **Check the protocol against the real Discord app**, on the owner's PC.
   The owner registers a Discord application in the Developer Portal
   (free). Its name should make clear it's this project and not an official
   id or Bethesda product, for example "Quake II (quake2-modern)", with no
   id or Bethesda logos. A small test command confirms: presence shows; the
   Join button appears for a second account; `ACTIVITY_JOIN` and
   `ACTIVITY_JOIN_REQUEST` arrive; accepting and declining work, all without
   OAuth. If any of that fails, this plan comes back for a decision before
   step 1. The application, "q2-modern" with an original icon, was
   registered on 2026-12-16 and its id is the default
   ([PR #82](https://github.com/isnotnullable/quake2-modern/pull/82)); the
   test with a second account is still to do.
1. ~~**Rich Presence** (`cl_discord 1`), with a scripted mock of the Discord
   side so CI can test the handshake, the messages and the silent failure
   without Discord~~ (built, [PR #48](https://github.com/isnotnullable/quake2-modern/pull/48);
   `tools/discord-mock`, run by CI on every push).
2. ~~**Join and Ask to Join** (`cl_discord 2`): join secret, party, the
   on-screen request with accept and decline, URL-scheme registration~~
   (built, [PR #48](https://github.com/isnotnullable/quake2-modern/pull/48)).
3. **Tie-ins** with the rest of item 5: invite links use the same
   `q2m1:` address check (built, [PR #91](https://github.com/isnotnullable/quake2-modern/pull/91);
   `cl_discord 3`), and Join from the server browser's entries (to do).

### Invite links and the friend download

Part of plan item 5, asked for by the owner on 2026-12-16: a friend who
doesn't have Q2 Modern gets it from a link, Q2 Modern finds their own Quake 2,
and they join the game. **Built** ([PR #91](https://github.com/isnotnullable/quake2-modern/pull/91))
and tested against a mock, with a Discord bot built and waiting to be
deployed. The release the page links to (r527) and the
[page](https://isnotnullable.github.io/quake2-modern/) are live.

- **Only the engine is shared.** The download is this repository's GPL
  build. id's game data is never in it, on the site or in a link; each
  player needs their own copy of Quake 2.
- **The link.** `invite` copies
  `https://isnotnullable.github.io/quake2-modern/join/#<ip:port>` to the
  clipboard. The address is the server the player is on; when hosting, it's
  `cl_discord_address` or the address the router opened ([Hosting](#hosting-a-multiplayer-game)).
  Single player, demos and private addresses are refused with a reason. The
  address is after `#`, so it never reaches GitHub's servers.
- **The invite page** (`site/join/`, published to GitHub Pages by
  `pages.yml`) checks the address (`host:port` only), then offers "Open in
  Q2 Modern" (`q2modern://connect/<ip:port>`), the Windows download
  (`releases/latest/download/quake2-modern-windows-x64.zip`, published by
  `release.yml`, run by hand) and `connect <ip:port>` as a fallback.
- **The `q2modern://` link.** With `cl_links 1` (the default) the game
  registers the link for the current user at start: `HKCU\Software\Classes`
  on Windows, an `x-scheme-handler` `.desktop` file on Linux; `cl_links 0`
  removes it. Not on macOS (no app bundle). A link opened while the game is
  running is handed to that copy (a named mutex on Windows, a file lock
  elsewhere, then `pending-connect.txt`), which connects; otherwise the game
  starts and connects. A link is accepted only if it's a plain `host:port`.
- **Finding the game data.** At start, unless `basedir` or `cddir` is given,
  the game looks for `baseq2/pak0.pak` (a real pak, over 1 MB): first next to
  itself, then the folder it remembered (`gamedata.txt`), then Steam (its
  libraries from `libraryfolders.vdf`), GOG (from the registry), and common
  folders. If none is found it asks: pick the folder, open the page on where
  to get Quake 2, or quit. The folder found is used through `cddir`, so saves
  and settings stay next to Q2 Modern. `gamedata` shows the folder in use;
  `gamedata find` forgets it and searches again at the next start. A
  dedicated server never asks.
- **Discord.** `cl_discord 3` ("Join link" in the menu) puts two buttons on
  the profile: "Join game" (the invite page for this game) and "Get Q2
  Modern". Discord doesn't allow buttons together with the Join of
  `cl_discord 2`, hence the separate mode.
- **The Discord bot** ([tools/discord-bot](tools/discord-bot)). The owner
  chose (2026-12-16) a public bot on Cloudflare Workers' free plan, so it
  runs without the owner's PC and any server can add it. `/q2 invite
  address:<ip:port>` posts "Join my Quake II game" with "Join game" (the
  invite page) and "Get Q2 Modern" buttons; `/q2 get` posts the download.
  It uses Discord's HTTP interactions: Discord signs each request and the
  worker checks it with the app's public key; it stores nothing, reads no
  messages, and needs no bot token at run time (the token is used once, on
  the owner's PC, to register the command, and is never saved). Addresses
  are checked as the game checks them, and private ones are refused. Tested
  by `test.mjs` in CI. Still to do: the owner deploys it (steps in its
  README). Nothing in the engine changes for it.


### Backlog (not soon)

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

- **64-bit Windows build with a 32-bit mod compatibility layer.** (First
  version done in PR #65 and checked on the owner's PC; the release build
  from 2026-12-17 on.) Run legacy
  32-bit `gamex86.dll` mods inside an embedded x86-32 emulator in the 64-bit
  engine: the mod's memory is mapped into the low 4 GB, and the game/engine
  API calls are thunked across the 32/64-bit boundary.
  - The emulator is **bridge32**: a separate, reusable library in its own
    repository (`bridge32`), under
    a permissive licence (MIT or zlib), written without any GPL-derived code,
    so it can be used in other projects and isn't tied to this GPL one.
  - Windows releases are 64-bit with bridge32 from 2026-12-17 (`release.yml`). CI builds 64-bit with both Visual Studio and MinGW; a 32-bit MinGW build stays in CI so the code keeps compiling there, but it is not shipped.
  - First version: [PR #65](https://github.com/isnotnullable/quake2-modern/pull/65), merged; see
    [32-bit mods in a 64-bit engine](#32-bit-mods-in-a-64-bit-engine-bridge32).

## Building

CMake builds everything. The Visual C++ 6 `.dsw`/`.dsp` files are still in the
tree but are not maintained.

    # Windows, Visual Studio 2019/2022 (64-bit). Get SDL3-devel-<ver>-VC.zip from
    # https://github.com/libsdl-org/SDL/releases and unpack it. 32-bit
    # gamex86.dll mods run through bridge32, fetched at the pinned commit
    # (or -DBRIDGE32_DIR=<checkout>)
    cmake -S . -B build -A x64 -DSDL3_DIR=C:/path/SDL3-<ver>/cmake
    cmake --build build --config Release

    # 64-bit Windows from Linux with MinGW-w64 (SDL3-devel-<ver>-mingw.tar.gz),
    # the release build, with bridge32 as above
    cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-x86_64.cmake \
          -DSDL3_DIR=/path/SDL3-<ver>/x86_64-w64-mingw32/lib/cmake/SDL3
    cmake --build build

    # The old 32-bit layout (gamex86.dll loaded natively, no bridge32) still
    # builds with -A Win32 or cmake/mingw-i686.cmake, but is not shipped

    # macOS (brew install sdl3) or Linux with SDL3 installed
    # (add -DQ2_BRIDGE32=ON to run 32-bit gamex86.dll mods through bridge32)
    cmake -S . -B build && cmake --build build

    # Any of the above as a release, without the test tools: add
    -DQ2_TEST_TOOLS=OFF

Everything lands in `build/release/`, laid out like an install. Copy the files
next to the `baseq2` folder of your own copy of the game (the game library goes
into `baseq2/`, the Modern game's into `modern/`). On Windows, `SDL3.dll` is copied next to `quake2.exe`.

Notes:

* The build defines `C_ONLY`: the portable C rasterizers are used instead of
  the 1997 MASM/inline asm. All performance work targets the C code.
* `Q2_TEST_TOOLS` (on by default) builds the engine's test tools: the
  `capture` command with its `capture_*` cvars (`tools/rendertest`,
  `tools/regression`) and the timedemo results file `bench_out` with
  `bench_demo`, `bench_quit` and `bench_shots` (`tools/benchmark`). A server
  can put any console text into a player's command buffer (id's
  `stufftext`, kept because mods rely on it), and `capture_cmd` goes to the
  system shell while `capture`'s out prefix and `bench_out` name any file,
  so the release build (`release.yml`) turns them off with
  `-DQ2_TEST_TOOLS=OFF` and checks that `quake2.exe` has none of their
  names in it. Local and CI builds keep them, so the tools run on those.
* x86-64 always does its float maths in SSE2. The 32-bit MinGW build is given `-msse2 -mfpmath=sse` for the same (32-bit MSVC already does it).
* Every build pins real-world behaviour; see
  [Real-world behaviour](#real-world-behaviour-not-undefined-behaviour) below.
* The Ogg/Theora/Vorbis decoders for HD cinematics are built from
  `third_party/` (Xiph, BSD licensed, decoder parts only, licences included).
* The mod installer's zip code is miniz 3.0.2 (MIT, `third_party/miniz`).
  Windows downloads use WinHTTP (linked); macOS and Linux load the system's
  libcurl at run time, so the game still starts without it (installs then
  say downloads need libcurl).
* 64-bit builds also make `q2onnx` (the texture tool's game-texture models).
  It includes only ONNX Runtime 1.24's C API headers (MIT,
  `third_party/onnxruntime`) and loads the library when it runs, so nothing
  of ONNX Runtime is linked or shipped.
* CI (`.github/workflows/build.yml`) builds Windows 64-bit with bridge32
  (Visual Studio and MinGW; MinGW's is the release build) and the 32-bit
  MinGW build (kept compiling, not shipped)
  for every pull request and every push to `main`, and a universal macOS
  binary for pushes to `main` and on demand (Actions > build > Run workflow).
  The built files are under each run's Artifacts. A newer push cancels the
  older run of the same branch or PR, and the macOS upload is retried once if
  GitHub's artifact service times out.

### Real-world behaviour, not "undefined behaviour"

The project's rule: a language is a tool running on real hardware. What the
C standard leaves "undefined" still does something definite on a real
compiler and CPU, and this code (id's and ours) may rely on it, including C
idioms such as union type punning. The catch is the optimizer: GCC, Clang
and MSVC assume undefined behaviour never happens, and use that to drop
overflow checks, null checks or whole loops. So the build makes the
real-world behaviour official, in `CMakeLists.txt`, for every target
(engine, renderers, game libraries, tools, and bridge32 when it is built in):

| Behaviour | GCC / Clang | MSVC |
|---|---|---|
| Signed integer overflow wraps (two's complement) | `-fwrapv` | no switch: see below |
| Pointer arithmetic wraps | `-fwrapv-pointer` (GCC 8+, Clang 20+), `-fno-strict-overflow` (GCC) | not exploited |
| No type-based alias analysis: pointer casts and union punning read the bytes | `-fno-strict-aliasing` | MSVC never does type-based alias analysis |
| Null checks kept even after a dereference | `-fno-delete-null-pointer-checks` | MSVC doesn't remove them |
| Loops with no side effects are not assumed to end | `-fno-finite-loops` (GCC 10+, Clang 12+) | not exploited |

Each GCC/Clang flag is checked first, and one the compiler doesn't know is
left out. MSVC is the gap: since its 2016 optimizer it may assume signed
overflow can't happen, and the only switch against that is undocumented
(`/d2UndefIntOverflow-`, earlier `/d2SSAOptimizerUndefinedIntOverflow-`).
The build tries both, but the Visual Studio 2022 in CI rejects both
(error C1007), so MSVC builds get neither; the MinGW builds have the full set. There are no C++ units; if one is added, union punning works there
too under these flags (GCC, Clang and MSVC all define it in practice).
`tools/discord-mock` and `tools/portmap-test` build their test programs with
the same flags. The Visual C++ 6 project files and the 1997 makefiles
aren't maintained and don't get them.

Cost, measured on a 4-core Xeon in the cloud (Linux x64, GCC 13, demo1 in
the software renderer at 1920x1080, five runs each, medians): 40.3 -> 40.5
fps on one thread and 97.1 -> 96.6 fps on four, both within run-to-run noise,
and the frames are pixel-identical (screenshots at frames 100, 300, 500 and
650 match byte for byte). bridge32's own benchmark with the JIT moved by
+0.9% (GCC) and -2.7% (Clang) in total, also noise. The owner's Windows
builds haven't been timed with and without these flags.

## Base version: 3.21

id's GitHub repository holds the 3.19 source, although id's later GPL
release (December 2001) was 3.21. This tree started from 3.19 and now carries
every portable 3.20 and 3.21 change from that release:

* No more spawning or teleporting while looking at the floor or ceiling.
* Function keys work during demos (F12 screenshots, a fast-forward bind).
* Oversized network packets are skipped with a warning instead of
  disconnecting, and network errors name the address.
* Flowing translucent water works in the software renderer (no more
  "D_SCAlloc: bad cache width 16384"), and in GL.
* Colour shells blend as they did before 3.19.
* Linked models above index 127 draw correctly (the "extreme lag" on servers
  with old-style VWep).
* Players joining during an intermission are moved to the intermission view;
  a joining player can no longer be left invisible.
* Railgun shots pass through gibs.
* `needpass` server variable for server browsers; `logfile 3` appends.
* GL uses `GL_ARB_multitexture` (SGIS is kept as a fallback).
* Player skins only reload when they actually change.
* `allow_download` is on by default, as in 3.21.
* The CTF game source gets the same fixes.

Left out: 3.21's Linux X11/GLX/svgalib code (replaced by SDL), and its
invert-mouse menu change, which toggled `m_pitch` instead of reading the box.
The C mixer volume fix in 3.21 is the one already made here in v8.

The version is shown in the console corner as `v3.21 modern r<N> <hash>`: id's
base version, then this build's git commit count and hash. The `version` cvar
(seen by server browsers) keeps id's fields first and ends with the same build
id.

## Platforms and 64-bit

The Win32 window, DirectDraw, DirectSound and WGL code is replaced by one
platform layer on SDL3 in `sdl/`. The game and renderers sit on top of it
unchanged. The old `win32/` window, input and sound files are still in the
tree but are no longer built.

| file | job |
|---|---|
| `sdl/sys_sdl.c` | `main()`, main loop, errors, dedicated console, game library loading |
| `sdl/vid_sdl.c` | loads `ref_soft` / `ref_gl` / `ref_vk`, mode list, Alt+Enter, window position |
| `sdl/in_sdl.c` | event pump, keyboard, mouse |
| `sdl/snd_sdl.c` | sound output |
| `sdl/rw_sdl.c` | software renderer window and present path |
| `sdl/glimp_sdl.c`, `sdl/qgl_sdl.c` | OpenGL window, context and function pointers |
| `sdl/vkimp_sdl.c` | Vulkan window for `ref_vk` |
| `sdl/q_shunix.c` | memory, time and file helpers for macOS/Linux (`win32/q_shwin.c` on Windows) |

* **Windows** is 64-bit: releases are 64-bit (MinGW) from 2026-12-17, and CI
  builds 64-bit with both Visual Studio and MinGW. The engine loads a 64-bit
  `game.dll` natively and runs 32-bit `gamex86.dll` mods through bridge32
  (next section). Saved games are not interchangeable between the 32-bit
  and 64-bit builds (the structures hold pointers). id's check refused only
  a save from a build made on another day, and release r490 (32-bit) was
  built the same day as the first 64-bit builds, so its saves would have
  been read as 64-bit ones. A 64-bit game now writes its build date with
  " 64" after it, so the other build's saves are refused as "Savegame from
  an older version" instead of being loaded wrongly; 32-bit builds still
  write the date alone, as id's did. The 32-bit MinGW build (`gamex86.dll`
  loaded directly) is still compiled by CI but not shipped.
* `Sys_FindFirst` (Windows) kept `_findfirst`'s handle in an `int`. In a
  64-bit build that handle is a heap address, and when it lay above 4 GB the
  cut-down handle crashed `_findnext` / `_findclose` in ntdll: about one map
  load or save in three crashed on the owner's PC (the save folder is
  listed on every new game and save). Found by the 64-bit regression; a
  check of every 64-to-32-bit narrowing in the Windows build (Clang's
  `-Wshorten-64-to-32`) found no other one that holds a pointer or handle
  (the rest are string lengths and pointer differences, and Winsock's
  `SOCKET`, whose values fit in 32 bits).
* Loading a save could fail on 64-bit Windows with "ReadLevel: function
  pointers have moved" (one run in ten on the owner's PC), and the error
  then killed the process. Two causes: `game.dll` can load at another
  address after the game restarts (ASLR), and id's Windows build refused
  any level saved at another address even though function pointers are
  saved as offsets from `InitGame` (id's Linux build only noted the move,
  and Windows now does the same, in id's game and in CTF); and an error in
  game code unloads the game and then `longjmp`s back across the game's
  stack frames, which 64-bit Windows unwinds through the game's unwind
  tables, already freed (`STATUS_BAD_FUNCTION_TABLE`). The game library is
  now freed only when the next one is loaded.
* The software renderer's `sw_profile` keeps full 64-bit addresses (it cut
  them to 32 bits before, so the 64-bit build's profiles pointed nowhere).
* **macOS and Linux** build 64-bit (`game.dylib` / `game.so`). That needed
  `offsetof` instead of pointer-to-int casts in the save-game field tables and
  the server's entity links, a 32-bit MD4 word, a fixed vertex stride in the
  software renderer's transparent-surface code, and signed z-buffer offsets.
* Small fixes for modern compilers: forward slashes in `#include` paths, and
  conflicting prototypes in `g_items.c`, `gl_local.h`, `snd_win.c` and `sys_win.c`.
* Testing: the 64-bit Windows build passed a full regression against the
  32-bit one on the owner's PC ([results](tools/regression/results/2026-12-19-2990wx.md)):
  software and Vulkan pixel-identical on every frame of the renderer
  suite's 20 demos, OpenGL within one colour level, the game code identical
  native and bridged; software is about 20% slower on x64 (open). Windows is
  played on real hardware. Linux was run-tested in a
  virtual display with both renderers (Mesa), including a map, transparent
  surfaces, a cinematic and sound. macOS builds in CI but has not been run on
  real hardware.

### 32-bit mods in a 64-bit engine (bridge32)

[bridge32](https://github.com/isnotnullable/bridge32) is a separate MIT-licensed
library that loads a 32-bit x86 Windows DLL into a 64-bit process and runs its
code (an x86-32 JIT on x86-64 hosts, an interpreter elsewhere), with a built-in
kernel32 and C runtime. `server/sv_bridge32.c` is the Quake 2 side: it gives
the guest DLL a 32-bit `game_import_t` and gives the server a normal
`game_export_t`.

* **When it's used:** 64-bit builds with bridge32 compiled in (on by default
  for 64-bit Windows, `-DQ2_BRIDGE32=ON` on 64-bit Linux and macOS) take the
  game from the first game folder that has one, the mod's and then baseq2's.
  In that folder the native `game.dll`/`game.so` comes first and
  `gamex86.dll` second; `sv_bridge32 1` puts `gamex86.dll` first. So a mod
  that ships only `gamex86.dll` runs it, and a mod with its own native
  library runs that. A folder whose library won't load stops with an error
  instead of running baseq2's game. (Before PR #103 the native library was
  searched for in every folder first, so baseq2's `game.dll` won over a
  mod's `gamex86.dll` and the mod silently ran as plain Quake 2 unless
  `sv_bridge32 1` was set. The regression script always set it, which is
  why that wasn't caught; it now also runs a mod folder with the default.)
* **Edicts:** the game's edicts stay in guest memory in the 32-bit layout. The
  server works on a host-layout mirror of the part it knows about (entity state,
  the client's player state, bounds, solidity, links), written to the guest
  before each game call and read back after it, and read back mid-call for each
  edict a trace or area search touches, so collision always sees the game's
  latest values. Pointer fields (client, owner) are translated, and the
  server's area links stay in the mirror.
* **Everything else:** cvars handed to the game are guest copies kept in step
  before each call; `TagMalloc`/`FreeTags` use the guest heap; `trace_t`
  surfaces point at a guest copy of the map's surfaces; `Pmove` runs in the
  engine and calls back into the game's own trace; `gi.error` ends the game
  call and then drops the server as usual; save games go to the same files,
  through the guest's C runtime.
* **What a bridged mod can touch (PR #103):** the guest sees the install
  folder (`basedir`) as its current directory, as a 32-bit mod did under id's
  `quake2.exe`, and can read anything in it. It can write, create, rename and
  delete only in its own game folder (the mod's, or baseq2 for a bridged
  baseq2 game), and never a program file there (`.dll`, `.exe`, `.so`,
  `.dylib`, scripts, shortcuts), so it can't overwrite `quake2.exe`, a
  renderer or a game library, or plant a native library for the engine to
  load next time. bridge32 enforces it (its `write_dir` and
  `protect_programs`, added for this in its PR #53); paths with `..`, drive
  letters, UNC names and `:` were already refused, and `system()` is a stub.
  The game's `num_edicts` lives in guest memory, so a mod can write anything
  there: a count outside 0 to `max_edicts`, or an edict's client pointer
  outside the guest's memory, is now a game error (the server drops, as for
  `gi.error`) instead of a read or write past the engine's edict mirror. (A
  32-bit mod under id's own engine had the whole PC; this keeps bridge32 the
  sandbox it is built to be.)
* **rand():** a native `gamex86.dll` shares the C runtime's `rand()` state with
  the engine, which stirs it every server frame, so the bridged game's `rand`
  and `srand` call the engine's own C runtime too. Without that the two drew
  different numbers and parted ways within a few frames.
* **Clip brushes:** id pointed brush sides with no texture (clip brushes) at
  `map_surfaces[-1]`, so a trace that hit one gave the game whatever memory
  lay before the array as its surface (here, contents bits that read as
  surface flags). They now get the empty `nullsurface`, natively too. This was
  the last difference between native and bridged runs.
* **Not covered yet:** an engine `Com_Error` raised inside a game call (rare:
  bad configstring index and the like) jumps out of the emulator without
  unwinding it; bridge32 runs a guest single-threaded, so a mod that starts its
  own threads isn't supported.
* **Real mods (PR #95), in a cloud container with the 64-bit Linux build:**
  * **Gloom** 1.5a (`1.4tm0.15a`), built as a 32-bit `gamex86.dll` from
    its GPLv3 source, loads bridged, spawns gloom1a and gloom2 and runs
    1,000 `gamebench` frames on each. Positions and health are the same
    frame for frame with bridge32's JIT and its interpreter. The checksums
    differ from run to run because Gloom seeds its random numbers from the
    clock. The scripted player stays a spectator (Gloom makes players pick
    a team first), so this covers the server side, not combat. Gloom's
    source isn't 64-bit clean: built as a native 64-bit `game.so` it
    crashes in `InitGame`, so for now the 32-bit DLL through bridge32 is
    the way to run it. Under the rule for mods with source (see
    [Mod installer](#mod-installer)) Gloom is to be built native 64-bit;
    a first pass at that port, which fixes the `InitGame` crash (a Gloom
    variable named `login` clashed with a system function), is saved on a
    branch; the x64 regression it waited for passed (PR #97).
  * **Action Quake 2:** the original AQ2:TNG 2.81 Windows DLL (2004, MSVC
    7.1) stops while the game starts: it imports Winsock (`wsock32.dll`, 17
    functions by ordinal, for its IRC feature) and calls `WSAStartup`, and
    the bridge32 commit pinned then had no Winsock. It is a bridge32
    issue, reported to that project. bridge32 has since added Winsock as an
    optional add-on module (its PR #47, off unless built in and enabled by
    the host), which the pinned commit includes since PR #103; it isn't yet
    checked against these 17 imports, and this build doesn't enable it.
  * `gamebench`'s scripted player now carries an `ip` key in its userinfo,
    as a real connect does: Gloom refused it without one.

`gamebench <frames> [file [dumpfrom]]` (any build, dedicated server) measures the game
code: it puts a scripted player in client slot 1 (no network), gives it god
mode, runs, turns, jumps and fires on a fixed script so monsters wake and
fight, and times each frame's `ClientThink` + `RunFrame`. After every frame it
checksums every edict in use, so the same DLL must give the same checksums
natively and bridged; from frame `dumpfrom` on, the file also gets every
edict, to find where two runs part ways. A `-` ends a `+` command on the
command line, so keep dashes out of the file name. For example:

    quake2 +set dedicated 1 +set coop 1 +set sv_bridge32 1 +map base1 +gamebench 1000 bench.txt +quit

(A dedicated server now runs the rest of the command line after `+map`; it used
to wait for a client that never came. On Windows it also no longer stops with
"Error getting # of console events" when a script starts it with stdin
redirected or closed: it just reads no console input then.)

Results, 1,000 scripted frames per map:

* **Same world, frame for frame.** On the owner's Threadripper 2990WX, the
  installed `gamex86.dll` in the 32-bit build and the same file bridged in the
  64-bit build give identical checksums every frame on base1, base2 and jail1
  (base1 used to part ways at frame 118, where the player lands on a clip
  brush; see "Clip brushes" above). They also match frame for frame in a cloud
  container between the 64-bit native `game.so` and the 32-bit SSE2
  `gamex86.dll` bridged. bridge32's JIT and interpreter always
  agree. An x87 build of the same sources differs for a while (80-bit
  intermediates), as it would natively.
* **Speed.** Game code per 100 ms server frame, median of each run (the PC
  ran each three times; they agree within a few percent). This table was
  measured with bridge32 at its PR #17 (`7fdeee9`); the newer bridge32 the
  build now fetches is about a third faster (next item):

| map | native 32-bit | bridged (JIT) | ratio |
|---|---:|---:|---:|
| base1 | 63 µs | 166 µs | 2.6x |
| base2 | 88 µs | 244 µs | 2.8x |
| jail1 | 82 µs | 257 µs | 3.1x |
| base1, bridge32's interpreter (`BRIDGE32_JIT=0`) | | 666 µs | 10.6x |

  That is 0.2 to 0.3% of a server frame, so single player and small servers
  don't notice it; a 32-player server with bots would want the native 64-bit
  `game.dll` where there is one. In the cloud container (Xeon, 2.3 GHz,
  64-bit Linux), base1 is 49 µs native 64-bit against 140 µs bridged.
* **bridge32 at its PR #43 (`045b675`, 2026-12-16).** The build now fetches
  bridge32's latest `main`, the candidate for its version 1.0, with the
  translator work of its PRs #18 to #43 (integer code, x87 and SSE frames
  near native speed on its own benchmark). In a cloud container (64-bit
  Linux, `gamebench 1000`, three runs of each, median of the per-run
  medians), against the native 64-bit `game.so` on the same machine:

| map | native 64-bit | bridged, `7fdeee9` | bridged, `045b675` | faster by |
|---|---:|---:|---:|---:|
| base1 | 36 µs | 112 µs (3.1x) | 82 µs (2.3x) | 27% |
| base2 | 49 µs | 164 µs (3.3x) | 115 µs (2.4x) | 30% |
| jail1 | 52 µs | 189 µs (3.6x) | 110 µs (2.1x) | 42% |

  Every frame's checksum, position and health are the same in all 15 runs
  of each map: native, and the CI's 32-bit `gamex86.dll` and the owner's
  installed one, each bridged with both commits. The slowest frames
  (99th percentile) are a little slower than before, about 250 to 360 µs
  against 230 to 350 µs, probably because the newer JIT translates larger
  pieces of code the first time it meets them (not measured). The gap to
  native is wider here than on bridge32's own benchmark, which doesn't
  include the engine's side of a bridged game (the edict mirror and the
  calls between host and guest); where that time goes hasn't been profiled.
  Not yet timed on the owner's PC.
* **bridge32 at its PR #53 (`06d07a6`, 2026-12-22, PR #103).** The pin moves
  from PR #43 to bridge32's current `main` for the write limits above, which
  also brings its PRs #44 to #52 (the public module API and its renames, the
  Winsock add-on, which this build doesn't enable, MMX in the translator,
  and UTC commit dates). In a cloud container (64-bit Linux, the owner's
  installed `gamex86.dll` and the native `game.so`, `gamebench 1000`), every
  frame's checksum, edict count, position and health is the same on base1,
  base2 and jail1 natively, bridged at PR #43, bridged at PR #53, and bridged
  from a mod folder with no `sv_bridge32` set. Speed is unchanged within
  this container's run-to-run noise (medians of three runs, bridged: base1
  114 against 99 µs at PR #43, base2 183 against 160, jail1 170 against
  194). Not yet run on the owner's PC.

## Display

### Window modes

`vid_fullscreen` takes three values:

| value | meaning |
|---|---|
| 0 | windowed |
| 1 | exclusive fullscreen (changes the display mode) |
| 2 | **borderless** (default): an undecorated window that covers the monitor, no mode change, instant alt-tab |

* The video menu's "fullscreen" option cycles through the three.
* Alt+Enter switches between windowed and the last fullscreen style used.
* Borderless uses the monitor the window was last on (`vid_xpos`/`vid_ypos`),
  so you can drag the window to another screen and switch.
* **Software renderer:** renders at `sw_mode` and the GPU scales the frame to the
  window with nearest-neighbour filtering, so it stays pixel-sharp.
  `sw_keepaspect 1` (default) adds letterbox/pillarbox bars; 0 stretches.
* **OpenGL renderer:** borderless always renders at the monitor's native
  resolution.
* The window only minimizes on focus loss in exclusive mode.
* The Windows build is DPI-aware, so display scaling (125%, 150%) does not blur
  the window or misreport the desktop size.
* **Vsync** is one setting for both renderers, `vid_vsync`: 0 off (default),
  1 on, 2 adaptive (tears only when a frame is late; on where the driver
  lacks it). It replaces `sw_vsync` and id's `gl_swapinterval`.

### Frame rate

id's client drew one frame per move it sent to the server, at most
`cl_maxfps` (90) a second. Now the two are separate (`cl_async 1`, default):

* Moves still go to the server at `cl_maxfps`, built exactly as before, so
  movement, jumping and strafe-jumping behave as they always did, and the
  server still runs at 10 frames a second.
* Frames are drawn at `vid_maxfps`: -1 the monitor's refresh rate (default),
  0 no limit, or a number. Between moves the view turns every frame (mouse
  and keys) and your own movement is predicted with the move so far, so
  high refresh rates are smooth; other entities are interpolated as before.
* `cl_async 0` gives id's behaviour back. Timedemos always use it, so their
  results compare with the original.
* `scr_showfps 1` shows the frame rate in the top right corner.

### Widescreen modes

Modes 0 to 9 are unchanged, so old configs still work.

| mode | size | | mode | size |
|---|---|---|---|---|
| 10 | 640x360 (16:9) | | 19 | 1280x800 (16:10) |
| 11 | 854x480 | | 20 | 1440x900 |
| 12 | 960x540 | | 21 | 1680x1050 |
| 13 | 1280x720 | | 22 | 1920x1200 |
| 14 | 1366x768 | | 23 | 2560x1080 (21:9) |
| 15 | 1600x900 | | 24 | 3440x1440 (21:9) |
| 16 | 1920x1080 | | 25 | **desktop** (native size of the current monitor) |
| 17 | 2560x1440 | | -1 | custom: `r_customwidth` x `r_customheight` |
| 18 | 3840x2160 | | | |

The software renderer's resolution limit went from 1600x1200 to 5120x2880.

### Hor+ field of view

With `cl_horplus 1` (default), `fov` is the horizontal FOV of a 4:3 view. Wider
screens keep the same vertical FOV and see more at the sides. 4:3 and narrower
screens are unchanged. `cl_horplus 0` restores the original behaviour.

## High-resolution UI

* Menus, HUD, console, centre prints and the inventory are scaled by an integer
  factor of screen height / 480 (1080p = 2x, 1440p = 3x, 2160p = 4x) with
  nearest-neighbour scaling of the original art, so it stays sharp and keeps
  its look. `scr_uiscale N` forces a scale (1 = original, 0 = automatic).
* OpenGL 2D art is no longer resampled to power-of-two sizes or filtered.

## Renderer fixes

Every fix to how a renderer draws, found or measured with the renderer test
suite ([tools/rendertest](tools/rendertest)), newest first within each
renderer. The goal is exactly zero differing pixels: Vulkan against OpenGL,
and software against OpenGL, with OpenGL as the reference. Numbers are the mean RGB difference out of 255 on demo1, on the
owner's GTX 1080 Ti unless they say otherwise.

| Where things stand | Software vs OpenGL | OpenGL vs Vulkan |
|---|---|---|
| Before the fixes (PR #66) | 7.02 (13.6% of pixels visibly different) | 0.011 (0.03%) |
| After PRs #72 and #74 | 2.54 (3.45%) | 0.011 (0.03%) |
| After PRs #77 to #79 (`main` at `5d7b97d`) | 0.70 (0.77%) | 0.011 (0.03%) |

### Software renderer

| PR | Fix | Effect |
|---|---|---|
| [#89](https://github.com/isnotnullable/quake2-modern/pull/89) | Crash fixed: at a pixel just outside a model triangle, #79's perspective drawer could convert an out-of-range skin position to a pointer below the skin | the Windows build crashed in stress32 (frame 2333) and q2dm3_thresh_immortal (frame 37644); both now run to the end on the PC, pixels against OpenGL unchanged |
| [#86](https://github.com/isnotnullable/quake2-modern/pull/86) | The same frames on every platform: its own sin, cos, tan and atan (fdlibm) instead of the C library's, no fused multiply-add (`-ffp-contract=off`), and entities drawn in a fixed order instead of sorted by memory address | Windows and Linux builds used to agree on only 89% of demo1's frames and 25% of the stress demo's; with the same game data they now match on every frame (with #89: all of demo1 and stress32_q2dm1, the first 30,000 of q2dm3_thresh_immortal); the cloud also needed the PC's `baseq2/players` |
| [#79](https://github.com/isnotnullable/quake2-modern/pull/79) | Models drawn as OpenGL draws them: perspective-correct skins, OpenGL's power-of-two skin size, OpenGL's roll direction | demo1 to 0.73 in the cloud |
| [#78](https://github.com/isnotnullable/quake2-modern/pull/78) | Wall light sampled at texel centres, as OpenGL's lightmap | part of 2.61 to 0.73 |
| [#77](https://github.com/isnotnullable/quake2-modern/pull/77) | True colour rounds to nearest, as GPUs filter and blend | part of 2.61 to 0.73 |
| [#76](https://github.com/isnotnullable/quake2-modern/pull/76) | macOS arm64 build fixed (`r_simd_sse41`), broken by [#72](https://github.com/isnotnullable/quake2-modern/pull/72) | build only |
| [#74](https://github.com/isnotnullable/quake2-modern/pull/74) | True-colour models lit as OpenGL lights them (`sw_lightcurve 1`) | 3.04 to 2.61 in the cloud |
| [#72](https://github.com/isnotnullable/quake2-modern/pull/72) | True-colour walls lit as OpenGL lights them (`sw_lightcurve 1`): the light curve was the largest single cause | 7.26 to 3.51 in the cloud |
| [#66](https://github.com/isnotnullable/quake2-modern/pull/66) | Thread race: a model cut by the right screen edge could be drawn by the wrong band of rows, a few pixels different from run to run | frames now identical across runs and thread counts |

### Vulkan

| PR | Fix | Effect |
|---|---|---|
| [#85](https://github.com/isnotnullable/quake2-modern/pull/85) | The one-shot command buffer is reused instead of allocated anew each time | long sessions ran out of memory after about 95,000 frames (16 minutes at 100 fps) and quit; the [long-demo rerun](tools/rendertest/results/2026-12-16-long-53d11b5/report.md) draws all 120,281 frames of the longest demo |
| [#66](https://github.com/isnotnullable/quake2-modern/pull/66) | Frame readback for `capture`: one host-cached buffer, one copy | 2.3 to 33 frames a second while capturing |

### OpenGL

Nothing visual has changed: OpenGL is the reference the others are matched
to. It only gained the frame readback for `capture` ([#66](https://github.com/isnotnullable/quake2-modern/pull/66)).

### Still open

* Software vs OpenGL: 0.70 on demo1. The rest is lightmap detail, sky,
  water, the 2D art and particles.
* OpenGL vs Vulkan: 0.006 to 0.027 on every demo; no frame identical yet.
  [PR #94](https://github.com/isnotnullable/quake2-modern/pull/94) (open)
  draws particles, most of the difference, as the same quads in both:
  demo1 from 0.042 to 0.002 in the cloud (Mesa), not yet run on the PC.
* Software vs OpenGL, exactly:
  [PR #93](https://github.com/isnotnullable/quake2-modern/pull/93) (open)
  adds `gl_measure`, which records how the installed GPU rounds texture
  times lightmap, texture times vertex colour, and bilinear filtering. On
  Mesa these are exact formulas; OpenGL filters texture and lightmap
  separately per pixel, so exact walls need a per-pixel path in software
  (the next step after it).
* q2dm2_naymlis_randy: on the demo's last frame the renderers are at
  different game times.
* q2dm7_b100d_skyline: software on the PC stopped early (frame 71,466 before
  PR #89, 70,318 on `34093fb`); to rerun with PR #89.

## Software renderer

### Crash fixes

* **Crash at 2048 px and wider** (for example New Game at 2560x1440): edge x
  positions used 12.20 fixed point, which overflows at x = 2048. They now use
  16.16. The span buffer (too small for 3440 wide) and the particle size shift
  (negative above about 2400 px) were fixed in the same pass.
* **Underwater warp** overflowed its tables above 1280 px wide. The view is now
  warped at full resolution, with wave period and amplitude scaled to the screen
  height, so it looks like the original but sharp.
* **Crash on thin sprites and beams at the view edge** (for example
  hyperblaster bolts): a polygon whose right edge clamped to no rows at all
  made `R_PolygonDrawSpans` walk past the end of its span list. It now
  returns early.
* **Crash in models' perspective-correct skins** (Windows, stress32 and
  q2dm3_thresh_immortal): at a pixel centre just outside a model triangle,
  where 1/z is nearly 0, the skin position could be far past 2^31, and the
  float-to-int conversion turned it into a pointer below the skin. It is now
  clamped to the skin first ([PR #89](https://github.com/isnotnullable/quake2-modern/pull/89)).
* **Switching renderer in a game** (`vid_ref`, e.g. soft to GL) could stop
  with "Bad modeltype": explosions, beams and lasers still on screen kept
  model pointers from the renderer that had just been unloaded. They are now
  cleared when the new renderer loads the map.

### Performance pass

Micro-benchmark of the C paths, 32-bit gcc -O2, 1920x1080 frame:

| routine | before | after | |
|---|---|---|---|
| `D_DrawSpans16` (textured world surfaces) | 3.68 ms | 2.25 ms | -39% |
| `D_DrawTurbulent8Span` (water/slime/lava) | 5.14 ms | 2.77 ms | -46%, identical output |
| `R_DrawSurfaceBlock8_mip0` (surface cache build) | 1.62 ms | 1.54 ms | -5%, identical output |

1. SSE2 math: x87 `(int)float` casts reload the FPU control word twice each.
2. `D_DrawSpans16` really subdivides by 16, like id's asm did (the C version
   divided every 8).
3. Inner loops run on local variables instead of globals the compiler had to
   reload after every byte store.
4. Surface cache sized for HD: 12 bytes per pixel instead of 3 (about 25 MB at
   1080p). `sw_surfcacheoverride` still overrides it.
5. Present path: the 8-bit frame is expanded to 32-bit through a 256-entry
   table, so palette flashes cost nothing and scaling works.

Full-game numbers (timedemo, by build and CPU setup) are in
[Software renderer performance](#software-renderer-performance).

### Software renderer performance

![Software renderer fps / 100 by CPU cores and threads, three looks](docs/bench/sw-thread-scaling.svg)

Thread scaling on the Threadripper 2990WX (Zen+, 32 cores / 64 threads, GTX
1080 Ti), timedemo demo1 at 2560 × 1440, 64-bit build r308 (`main` plus the
64-bit fixes and `sw_threads` up to 64 from
[PR #63](https://github.com/isnotnullable/quake2-modern/pull/63); the renderer
is otherwise unchanged and its default, `sw_threads 0`, still stops at 32
threads), 2 runs a cell. Each setup is a process affinity mask over whole cores
(with or without their SMT sibling) and as many render threads as logical
CPUs, main thread included, unpinned. The scale is fps / 100 like the other
benchmark charts: 1.00 = 100 fps. Raw numbers:
[docs/bench/sw-thread-scaling.csv](docs/bench/sw-thread-scaling.csv).

| Setup | 8-bit | true colour | true colour + AI textures | 32-bit build: 8-bit / true colour / AI |
|---|---|---|---|---|
| 8c8t | 136.6 | 69.9 | 52.1 | 141.1 / 74.0 / 49.7 |
| 8c16t | 146.6 | 75.5 | 56.3 | 155.2 / 81.3 / 57.6 |
| 16c16t | 131.8 | 79.7 | 65.2 | 144.9 / 82.7 / 61.5 |
| 16c32t | 138.2 | 87.2 | 69.3 | 152.2 / 93.3 / 68.1 |
| 32c32t | 140.2 | 90.8 | 77.4 | (a 32-bit process can use at most 32 logical CPUs) |
| 32c64t | 133.2 | 93.2 | 76.0 | |

- The 8-bit renderer peaks at one die with SMT (8c16t); spreading over more
  dies doesn't help it, as its serial part and the present dominate.
- True colour keeps scaling to all 32 cores and 64 threads (70 to 93 fps).
- The AI-upscaled textures cost about a quarter of true colour's speed and
  scale best: 52 to 77 fps from 8 to 32 cores, flat from 32 to 64 threads.
- The 64-bit build picks AVX2 (start-up timing: C 280, SSE2 250, AVX2 230 us)
  where the 32-bit one picks SSE2 + SSE4.1, and is 4 to 10% slower in 8-bit
  and true colour; it is faster with the AI textures from 16 cores up.

Earlier builds (32-bit, sw_threads auto, filter on and off), from the history
chart this one replaces ([docs/fps-history.svg](docs/fps-history.svg)):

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

#### Other machines

Results files from `tools/benchmark` (`benchmark.bat` on Windows: every
renderer on the benchmark demos, one JSON file per machine in `benchmarks/`,
optionally uploaded as a pull request); `python3 tools/benchmark/charts.py`
rebuilds this part from all of them. See
[tools/benchmark/README.md](tools/benchmark/README.md).

<!-- bench:begin -->
![timedemo fps by machine](docs/bench/fps-by-machine.svg)

| Machine | GPU | Demo | Resolution | Build | Software | OpenGL | Vulkan | Software / OpenGL | Vulkan / OpenGL |
|---|---|---|---|---|---|---|---|---|---|
| AMD Ryzen Threadripper 2990WX 32-Core Processor, 64 threads | NVIDIA GeForce GTX 1080 Ti/PCIe/SSE2 | demo1 | 2560x1440 | 5418ac2 | 89.4 (1% low 60) | 951.7 (1% low 575) | 1040.8 (1% low 671) | 0.09x | 1.09x |
| AMD Ryzen Threadripper 2990WX 32-Core Processor, 64 threads | NVIDIA GeForce GTX 1080 Ti/PCIe/SSE2 | stress | 2560x1440 | 5418ac2 | 83.8 (1% low 49) | 702.9 (1% low 319) | 724.9 (1% low 361) | 0.12x | 1.03x |
| AMD Ryzen Threadripper 2990WX 32-Core Processor, 64 threads | NVIDIA GeForce GTX 1080 Ti/PCIe/SSE2 | demo1 | 2560x1440 | 0de4c6d | 73.2 (1% low 49) | 1621.2 (1% low 741) | 959.6 (1% low 549) | 0.05x | 0.59x |

Each chart below is one benchmark run (one machine, one demo, one build), newest build first. Every renderer, OpenGL included, is drawn on the same fixed scale: fps on each frame divided by 100, so 1.00 = 100 fps and 1.09 = 109 fps, higher is faster. Noise in one renderer's fps doesn't move the others' lines.

**demo1, build r261 5418ac2, 2026-12-15 (newest):** OpenGL 9.52 (952 fps); Vulkan 10.41 (1041 fps); software 0.89 (89 fps).

![demo1, build r261 5418ac2: each renderer's fps per frame divided by 100](docs/bench/index-2026-12-15-amd-ryzen-threadripper-2990wx-nvidia-geforce-gtx-1080-ti-r261-demo1.svg)

**stress, build r261 5418ac2, 2026-12-15 (newest):** OpenGL 7.03 (703 fps); Vulkan 7.25 (725 fps); software 0.84 (84 fps).

![stress, build r261 5418ac2: each renderer's fps per frame divided by 100](docs/bench/index-2026-12-15-amd-ryzen-threadripper-2990wx-nvidia-geforce-gtx-1080-ti-r261-stress.svg)

**demo1, build r232 0de4c6d, 2026-12-15 (older build):** OpenGL 16.21 (1621 fps); Vulkan 9.60 (960 fps); software 0.73 (73 fps).

![demo1, build r232 0de4c6d: each renderer's fps per frame divided by 100](docs/bench/index-2026-12-15-amd-ryzen-threadripper-2990wx-nvidia-geforce-gtx-1080-ti-demo1.svg)
<!-- bench:end -->

On the 2990WX, OpenGL itself lands at about 950 or about 1,600 fps on demo1
from one run to the next with the same build and settings: 1,621 in the
older run, 952 in the newest. Vulkan's own fps is about the same in both
(960 and 1,041), so the table's Vulkan / OpenGL column (0.59x against
1.09x) moves with OpenGL's noise; the charts' fixed scale doesn't.

#### By core count (v18)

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

### Texture filter: true colour, like GL (sw_texfilter 1)

`sw_texfilter 1` ("texture look: true colour" in Video, software) makes the
software renderer's 3D view look like the OpenGL renderer. It is off by
default; 0 is the classic 8-bit look, and `sw_texfilter 2` keeps the older
ordered-dither smoothing. The HUD, console and menus stay pixel-sharp 8-bit in
every mode.

What it changes:

* **World:** coloured RGB lightmaps and coloured dynamic lights, bilinear
  filtered textures, lit with OpenGL's maths (`sw_lightcurve 1`, the default):
  the lightmap times `gl_modulate`, the brightest channel capped at 255,
  multiplied into OpenGL's intensity-2 texture, with OpenGL's dynamic lights,
  so walls have OpenGL's brightness. `sw_lightcurve 0` keeps the earlier
  curve measured from `colormap.pcx`, brighter in darks and mids, like the
  8-bit renderer. On the renderer test suite's demo1 (1280x720, every frame),
  software against OpenGL went from 7.03 to 3.04 of 255 on average
  ([PR #72](https://github.com/isnotnullable/quake2-modern/pull/72)).
  Models too, as `gl_mesh.c` lights them: OpenGL's shadelight and its
  per-normal shadedots, capped at 1 as GL clamps vertex colours, on OpenGL's
  intensity-2 skins; demo1 then 2.61
  ([PR #74](https://github.com/isnotnullable/quake2-modern/pull/74)).
  Every filter, light and blend step rounds to nearest as GPUs do instead
  of truncating, which had made the picture 1 to 1.5 levels darker; demo1
  then 1.79 ([PR #77](https://github.com/isnotnullable/quake2-modern/pull/77)).
  Wall light is sampled at texel centres, as OpenGL's lightmap is
  ([PR #78](https://github.com/isnotnullable/quake2-modern/pull/78)).
  Models are drawn as OpenGL draws them: skin and light perspective-correct,
  the skin sampled from the texture OpenGL uploads (sizes rounded down to a
  power of two, so a 264x180 weapon skin is 256x128), and models turned the
  way OpenGL turns them around the roll axis (its `R_RotateForEntity` leans
  them the other way, which had put the bobbing view weapon a few pixels
  off); demo1 then 0.73, and visibly different pixels 3.52% to 0.83%
  ([PR #79](https://github.com/isnotnullable/quake2-modern/pull/79)).
* **Models and the view weapon:** bilinear skins, smooth light that takes the
  colour of the light around them; translucent models and quad/pent shells
  blend with their real alpha.
* **Sprites, beams, particles:** explosions, flares and beams are filtered;
  particles are round, soft-edged dots like GL's, the same size as GL's at
  every resolution (the original grew them with the view width until every
  particle was the largest size above ~1600 px). As in GL, particles and
  translucent models don't write depth, so their transparent edges never hide
  sprites or particles behind them.
* **Water, lava, slime, windows:** filtered and, where translucent, blended in
  32 bits. Glass is drawn at the texture's own brightness (unlit), as in GL,
  so its pattern and what's behind it show through. (The original drew every
  translucent surface as a 64x64 flowing texture through an operator
  precedence slip, so base1's window lost its emblem.)
* **Under water:** the underwater warp moves the true-colour frame too.
* **Sky:** uses GL's 24-bit `env/*.tga` when it is there instead of the
  posterized `.pcx`.
* **Screen tints** (quad, damage, pickups, underwater) cover the 3D view only,
  as in GL.
* **Screenshots** (`screenshot`, F12) save the true-colour frame as
  `quake_YYYYMMDD_HHMMSS_N.tga`, written in the background.

Not covered: stippled translucency (`sw_stipplealpha 1`) falls back to 8-bit. The surface cache grows from 12 to 40 bytes per
screen pixel while the filter is on.

How it works (ref_soft/r_tc.c): each surface cache entry has a 32-bit plane
beside its 8-bit one. Every true-colour writer also writes the 8-bit pixel and
records it; at present a pixel shows its 32-bit colour only if its frame tag is
current and the 8-bit frame still holds the recorded value, so anything drawn
later in 8-bit (HUD, menus) wins. The SDL3 presenter composes the frame
straight into its streaming texture, across the render threads.

### Multithreading (sw_threads, sw_threadaffinity, sw_maincore)

The software renderer uses every CPU core. At 2560x1440 on a Threadripper
2990WX (timedemo demo1) it runs at 123 fps with the filter off (52.7 fps
single-threaded before) and 69 fps with the filter on. On 8 cores it gets about
96 and 46 fps. Full numbers and charts, by build and by core count:
[Software renderer performance](#software-renderer-performance).

| cvar | default | meaning |
|---|---|---|
| `sw_threads` | 0 | render threads: 0 = every logical CPU (up to 32), 1 = single-threaded, N = N (up to 64) |
| `sw_threadaffinity` | 0 | where the threads run (Windows 10+): 0 auto (every CPU of the fastest class, so Intel E-cores are left out), 1 unpinned, 2 one L3 group (CCX/CCD), 3 one NUMA node, 4 physical cores pinned, 5 all logical CPUs pinned |
| `sw_maincore` | -1 | the main thread's core (Windows 10+): -1 auto (fastest core, render threads kept off it), -2 not pinned, N = logical CPU N |
| `sw_threadspin` | 0 | microseconds a render thread keeps spinning for the next batch of work before it sleeps; 0 = sleep at once, fastest on the 2990WX (not saved) |

The chosen layout is printed to the console (`cpu topology:`,
`software renderer:`, `main thread:`).

What runs in parallel, each thread taking bands of screen rows: world
surface spans and z, the sky, translucent surfaces, surface cache texel
fills, opaque model triangle setup and drawing (replayed per triangle in
the original order, so the z-buffer sees the same writes), true-colour
particles (they don't write z, so each band draws its rows of every dot in
order), and the present. Still serial: edge sorting, 8-bit particles, the
2D interface (whose scaled
blits copy repeated rows instead of redrawing them). The topology comes from GetSystemCpuSetInformation
(cores, L3 group, NUMA node, efficiency and scheduling class) and the L3 sizes
from GetLogicalProcessorInformationEx, so new CPUs need no table. `sw_maincore
-1` times the top-ranked physical cores once (about 0.1 s) and pins the main
thread (game, client, sound and its share of drawing) to the fastest; on the
2990WX that gained about 4%.

The output doesn't depend on the thread count, the SIMD path or the run:
the renderer test suite's frame hashes ([tools/rendertest](tools/rendertest))
are the same with 1 and 4 threads and with `sw_simd 0`. That check found a
race ([PR #66](https://github.com/isnotnullable/quake2-modern/pull/66)): a model triangle's span part took its first row from its first
span's address, which gave the next row when that span started just past
the right edge of the screen, so the band below drew those rows too, and a
few pixels of models cut by the right edge changed from run to run.

It doesn't depend on the machine either
([PR #86](https://github.com/isnotnullable/quake2-modern/pull/86)): the
first PC run found the 32-bit Windows build matching the 64-bit Linux one
on only 89% of demo1's frames (25% of stress32's). The C libraries' `sin`,
`cos`, `tan` and `atan` differ in the last bit, which moves a view angle
enough to shift an edge or a texel, so those come from `q_shared.c` (fdlibm's
kernels, bit-identical on x86-64, 32-bit SSE2 and ARM, within about 1 ulp);
GCC and Clang build with `-ffp-contract=off` so no machine fuses `a*b+c`
where another doesn't; and the client no longer sorts the scene's entities
by their pointers before drawing (that order changed with memory addresses
and is the draw order for models at the same depth or translucent ones).
With those and PR #89, every frame matches between the owner's PC and the
cloud (all of demo1 and stress32_q2dm1, the first 30,000 of
q2dm3_thresh_immortal), given the same game data, `baseq2/players` included.

A frame hands the threads about a dozen batches of work with short serial
gaps between them. The main thread spins for a batch to finish rather
than sleeping, and wakes only the render threads that are asleep, each on
its own semaphore; the counters every thread touches sit on cache lines of
their own. Render threads can also spin for `sw_threadspin` microseconds
before sleeping, but on the 2990WX that was no faster, so it is off.

### Profiler (sw_profile)

`sw_profile [seconds]` samples the main and render threads about every 1 ms
and writes `<gamedir>/swprof.txt` (every loaded module plus an address
histogram), to be symbolized offline against the same binaries. It needs no
admin rights. `+set sw_profile_auto N` starts an N-second profile at the first
frame with a world (for example when a timedemo starts), with no key presses.

### View edge strips fix

SCR_CalcVrect rounds the view width down to a multiple of 8 virtual pixels.
With UI scaling (e.g. 3x at 1440p) that left 6 and 10 pixel strips at the
screen edges with no 3D view in every renderer. A full-size view is now
snapped to the real screen edges, keeping the vertical FOV.

## Vulkan renderer

Added in [PR #13](https://github.com/isnotnullable/quake2-modern/pull/13).

* New renderer `ref_vk` next to `ref_soft` and `ref_gl`: pick **Vulkan** under
  Video > renderer, or `vid_ref vk`. It needs a Vulkan 1.1 driver (GeForce 600
  and newer, Radeon HD 7000 and newer, recent Intel); without one the game
  falls back to OpenGL.
* It draws with ref_gl's own scene code (the ref_gl sources built a second
  time with `REF_VK`), so it looks the same as OpenGL and has everything
  OpenGL has: the sharp integer UI scaling, smooth and true-colour
  cinematics and the same `gl_*` settings. Underneath, `ref_vk/qgl_vk.c`
  turns those OpenGL 1.1 calls into Vulkan draws, and `ref_vk/vk_backend.c`
  does the Vulkan work: swapchain, two frames in flight, a pipeline cache,
  texture uploads ahead of each frame's draws, and batching of draws with
  the same state into one indexed draw.
* The frame is drawn into an offscreen image that is copied to the window,
  so it keeps its contents between frames like the old GL back buffer,
  screenshots read it directly, and the water reflections that come next can
  render into other targets mid-frame.
* On Mesa's software Vulkan driver, with the game data, the world, lightmaps,
  models and HUD come out pixel-identical to OpenGL (within 1 of 255) on
  base1, jail1, power1, city1, fact1 and mine1, including sky, rockets,
  explosions, particles, screen blends, the menus and the scaled console. The
  validation layer reports no errors. On the owner's GTX 1080 Ti (Windows,
  NVIDIA driver, Vulkan 1.3) it loads, runs and looks the same as OpenGL.
  Not yet checked: classic `.cin` cinematics (the test data has none).
* Vsync is `vid_vsync`, as in the other renderers: 1 is vsync (FIFO), 2 is
  adaptive (FIFO relaxed where the driver has it), 0 is uncapped
  (IMMEDIATE, or MAILBOX with a spare image if the driver has no
  IMMEDIATE). The first 1080 Ti test used MAILBOX and was held to exactly
  twice the refresh rate (120 fps in timedemo against 903 for OpenGL).
* New cvars: `vk_validation 1` turns on the Khronos validation layer (needs
  the Vulkan SDK) and prints its messages to the console; `vk_device N`
  picks a GPU by its number in the console list (-1, the default, prefers a
  discrete GPU); `vk_speeds 1` prints, every 200 frames, the average frame
  time split into GPU wait, swapchain wait, recording, submit, present,
  frame-slot setup and time outside the renderer, plus draws, batches, new
  images and upload size per frame.
* While the window is minimized the swapchain is left alone. It used to be
  recreated every frame after waiting for the GPU, which cost about 3 ms a
  frame (the minimized 1080 Ti timedemos ran at 260 fps against 610 for
  OpenGL because of it).
* Speed on the owner's GTX 1080 Ti (timedemo demo1, `gl_swapinterval 0`,
  windowed): 910 fps at 1280x720 (OpenGL 877) and 962 fps at 2560x1440
  (OpenGL 841). A frame takes about 1.1 ms, of which recording the frame's
  ~1,300 draws (merged into ~150 batches) is 0.6 ms. Those numbers were
  held near 1 ms a frame by the timedemo pacing that
  [PR #38](https://github.com/isnotnullable/quake2-modern/pull/38) removed;
  without it, the benchmark measures 960 fps for Vulkan against 1,621 for
  OpenGL at 2560x1440 (see [Other machines](#other-machines)).
* Particles are round discs like OpenGL's. OpenGL draws them as smooth
  `GL_POINTS` when the driver has point parameters (every current one), and
  Vulkan has no smooth points, so it draws a quad facing the viewer with a
  disc texture at the same size (`gl_particle_size`, `gl_particle_att_*`,
  min and max, scaled with the view height). Before this, Vulkan used id's
  fallback 8x8 dot on a triangle, which looked like small square blobs
  ([PR #35](https://github.com/isnotnullable/quake2-modern/pull/35)).
* The AI-upscaled texture options (`r_upscaled`, `r_upscaled_pics`, PR #6)
  work in Vulkan too: it builds `ref_shared/r_upscaled.c` and loads textures
  through the same `gl_image.c`, and the options are on the same video menu
  page.
* Fix (OpenGL and Vulkan): `vid_fullscreen 0` at startup came up as
  exclusive fullscreen, because the "no display mode changes on this
  driver" check ran before the driver was known and flipped 0 to 1. Only
  exclusive fullscreen (1) is checked now.
* Fix: every frame read back (screenshots, and every frame of a renderer
  test capture) allocated a new Vulkan command buffer that was reset but
  never freed. A capture of a long demo grew until the 32-bit build ran out
  of address space and stopped after about 95,000 frames (the five longest
  demos of the first GTX 1080 Ti test run). One command buffer is now reused
  ([PR #85](https://github.com/isnotnullable/quake2-modern/pull/85)).
* The Vulkan C headers are in `third_party/vulkan`; the driver is loaded at
  run time through SDL, so no SDK is needed to build. Shaders are in
  `ref_vk/shaders` with their SPIR-V committed; `compile.sh` rebuilds it.

## Water reflections

In [PR #29](https://github.com/isnotnullable/quake2-modern/pull/29) (OpenGL
and Vulkan) and [PR #31](https://github.com/isnotnullable/quake2-modern/pull/31)
(software renderer, same design).

* `r_reflect 1` makes water reflect the room above it. It is off by default,
  and with it off nothing is drawn differently from before: the water keeps
  id's warped texture and translucency.
* One plane a frame. Before the world is drawn, the visible water surfaces
  that face up and lie below the eye, with water just below the middle of
  the surface (a corner can sit inside the bank,
  [PR #32](https://github.com/isnotnullable/quake2-modern/pull/32)), are
  weighed by their rough size on screen, and the level that matters most is
  chosen
  (`R_Reflect_ChoosePlane`). Only water on that level reflects; other water
  looks as it always has.
* The scene is drawn a second time from the eye mirrored through that plane,
  into a smaller image (`r_reflect_scale`, default 0.5 of the view), with
  everything below the plane clipped away by a user clip plane (OpenGL
  `glClipPlane`, Vulkan `gl_ClipDistance`). The view weapon and the water at
  that level, top and underside, are left out of the mirrored view.
* The water is then drawn as before and the reflection blended over it with
  projective texture coordinates, rippled a little with the water's own
  warp. The blend is a fresnel term, 0.2 looking straight down to 0.6 at
  grazing angles, scaled by the surface's own alpha for translucent water
  (`SURF_TRANS33`, `SURF_TRANS66`).
* The math is in `ref_shared/r_reflect.{h,c}` with no renderer types, so
  the renderers make the same choice and the same view. OpenGL's side is
  `ref_gl/gl_reflect.c` (fixed function: the mirrored view goes to a corner
  of the back buffer and is copied into a texture). Vulkan builds the same
  file; its OpenGL 1.1 layer gained `glClipPlane`, `glTexCoord4f` and
  `glCopyTexSubImage2D` (a blit from the offscreen frame image into the
  texture).
* Checked with the water scenes in `tools/scenes` on Mesa's drivers: OpenGL
  and Vulkan differ in under 0.1% of pixels with reflections on, reflections
  change about 5% of the base2 water scene, and under water nothing changes.
  The Vulkan validation layer reports no errors.
* On the owner's GTX 1080 Ti at 2560x1440 the two renderers' reflections
  match (0.13% of pixels differ) and nothing changes under water. The cost
  is the second scene pass: turning in place over base2's water
  (`timerefresh`), OpenGL drops from about 1,280 to 730 fps and Vulkan from
  about 1,260 to 880 fps.
* The software renderer (`ref_soft/r_mirror.c`) does the same with true
  colour on (`sw_texfilter 1`; the 8-bit renderer has none). The mirrored
  view is drawn by the ordinary renderer into the top left of the view
  before the main view draws over it, and its pixels are kept. The water
  plane is a fifth clip plane for the edge clipper, which makes an edge
  along the cut as it does for the screen sides (the sky box, only a box
  around the eye, is left uncut). Entities and particles under the water are
  left out. Water spans on the plane, opaque and translucent, blend the
  reflection in per pixel, bilinear, with the view ray, ripple and weight
  worked out every 16 pixels and stepped between.
* Checked against OpenGL on base2's water scene: the same reflection (the
  tunnel and the sky above the viewer), the same weight and ripple. The
  software renderer's translucent water is 0.30 opaque against OpenGL's
  0.33, as before, so its pool floor shows a little more. Headless on 4
  cores at 2560x1440, turning in place over the water goes from about 27 to
  18 fps; the mirrored view's world pass is most of it, and its size
  (`r_reflect_scale`) changes little, since the cost is in the BSP walk and
  edge setup rather than in pixels.
* On the owner's GTX 1080 Ti (build r185, base2's water scene, software
  with `sw_texfilter 1`) all three show the same reflection; OpenGL and
  Vulkan are practically identical, software a little sharper:

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| ![Software renderer, water reflection](docs/compare/water-reflect-soft.jpg) | ![OpenGL renderer, water reflection](docs/compare/water-reflect-gl.jpg) | ![Vulkan renderer, water reflection](docs/compare/water-reflect-vk.jpg) |

## Cinematics

### Classic videos

* Shown at the correct aspect ratio, pillarboxed (`cin_keepaspect 1`).
* Smooth bilinear upscaling (`cin_smooth 1`; 0 = original sharp pixels). The
  software renderer does it in true colour at present. OpenGL uploads the full
  320-wide frame instead of squeezing it into 256 pixels.
* Consecutive frames are cross-faded to soften the 14 fps judder (`cin_blend 1`).

### HD and AI-upscaled videos

Options > cinematics picks which version plays (`cin_mode`):

* **classic** (0, default): the original 320x240 `.cin` files.
* **HD remaster** (1): the 2023 remaster's 1080p Ogg Theora videos, played
  straight from your own Steam install (`rerelease\baseq2\video\*.ogv`, found
  through the registry and Steam's library list; `cin_hdpath` overrides the
  folder), or from `baseq2/video/hd/<name>.ogv`. Nothing is copied or changed.
* **AI upscaled** (2): `baseq2/video/ai/<name>.ogv`, made only from the
  original `.cin` files with [`tools/upscale-cinematics`](tools/upscale-cinematics)
  (Real-ESRGAN `realesr-animevideov3` 4x to 1280x960, RIFE 14 to 28 fps,
  then Lanczos to the output size, Theora/Vorbis via ffmpeg). The output size
  defaults to the desktop resolution with the 4:3 picture fitted inside it;
  `-Resolution WxH` picks any size and `-Stretch` fills it.
  Changing the size later only re-encodes, from the kept frames.
  `upscale.ps1 -Gui` opens a settings window (model, denoise, interpolation,
  deband, sharpen, grain, size) whose Preview button upscales sample frames
  and opens a side-by-side comparison page; the texture tool shares the window
  and page ([`tools/upscale-common`](tools/upscale-common)).
  They are generated on your own PC and never stored in this repository.

If the chosen version is missing (the id logo has no HD version, for example),
the classic `.cin` plays. HD/AI videos keep their own aspect, are timed by the
frame numbers in their Ogg granule positions (encoders, the remaster's included,
leave out unchanged frames, and the previous picture stays up for them), are drawn in true colour by both renderers, and their audio is resampled
for the mixer (switched to 44 kHz while they play). The GL cinematic texture is
re-created after `vid_restart`.

## AI-upscaled textures

Two options in the video menu, both off ("original") by default. OpenGL and
Vulkan have both; the software renderer has both in true colour
(`sw_texfilter 1`):

* **world graphics** (`r_upscaled 1`): wall textures, skies, model and player
  skins, sprites. In the software renderer, with the texture filter (true
  colour) on: walls near the camera at 2x and model skins at 4x (see below).
* **menu and HUD art** (`r_upscaled_pics 1`): menu, HUD and console pics,
  hybrid: the AI paints the background, but text, digits and outlines, and
  anything the AI changed, are drawn from the original itself, smoothly
  scaled (Lanczos), so letters are never misspelt or smeared and have no
  pixel stair steps. Small or dim lettering
  is found by its cluster of fainter steps and drawn the same way. The
  console and menu font uses no AI at all: each original 8x8 glyph is
  scaled on its own and its edge sharpened back, so letters keep their exact
  shapes with clean smooth outlines; OpenGL draws it filtered, since the
  menu shows it smaller than its 4x size. On
  screens wider than 4:3 the console background is a 16:9 version
  (`pics/conback_wide.png`) whose sides are made of the original's own
  grain, in patches from its outer band over its row-by-row shading, so it
  isn't stretched, has no seam and shows no mirror image; with the option off the
  original stretched background is kept.

Wall textures and model skins with lettering (signs, exit and level-end
boards, labelled panels, stencilled crates, doors and train cars, the rocket
and bomb markings; `text_textures` in `q2texprep.c`, found by looking at every
wall and skin of the game) get the same treatment as the menu text: the AI
surface stays, but their letters come from the smoothly scaled original, and
they get no added grain. Signs that are mostly lettering (exit and level-end
boards, base1's "INSTALLATION" sign; `text_signs`) are the original smoothly
scaled with no AI at all, since dim or embossed letters still came out
misspelt from the mix.

When an option is on, each texture of that kind is replaced by
`<mod>/upscaled/<original path>.png` if it exists (e.g.
`baseq2/upscaled/textures/e1u1/floor1_1.png`); anything without one keeps the
original. The replacements are made on your own PC from your own pak files only,
with [`tools/upscale-textures`](tools/upscale-textures) (`q2texprep`, built
with the game, plus Real-ESRGAN `realesrgan-x4plus` at 4x), and are never
stored in this repository. Tiling textures get a wrapped border while being
upscaled so they stay seamless, each keeps the original's average colour, and cut-outs keep the original's crisp
transparency. Real-ESRGAN reads fine dither (diamond plate, rust, the
console's grain) as noise and smooths it away, so when a result keeps less
than 70% of the original's contrast at the original size, `q2texprep`
restores it by back-projection: the difference between the original and the
result shrunk back is grown and added, a few times over, which puts the
original's grain back under the AI's sharper edges (the original is kept if
that still falls short). A short list keeps the original outright, where the
AI invents content: the armor, key, bandolier, help and commander's head HUD
icons, the space sky (`env/space1*`, it loses faint stars), the rocket
explosion skin, and warp liquids (water, lava, slime; found by their warp
flag). Plain surfaces the AI made plasticky get grit back at
the full resolution: new fine noise, tinted like the surface, is added to
the plain parts of walls and skins and kept off busy detail such as
markings (seamless on tiling walls, the same every run). Model skins are padded before upscaling
using the model's own texture coordinates, so the black gutter between UV
islands no longer darkens the seams. The engine keeps every texture's original size for texture
coordinates and layout, so only the sharpness changes. GL textures may now be
up to 4096 pixels (or the card's limit) instead of 256. Changing an option
restarts the renderer. Vulkan builds the OpenGL renderer's image code
(`gl_image.c`) and so gets the same options. The loader
(`ref_shared/r_upscaled.c`, PNG via `stb_image`) is shared with the software
renderer, which uses the same files in true colour (`sw_texfilter 1`): a wall's
nearest mip gets a surface-cache plane at twice the texel resolution (colour
from the upscaled texture area-averaged to 2x, light interpolated at the finer
step, fullbright texels still decided by the 8-bit texel underneath), unless
that plane would pass 1 MB; farther mips, water, translucent surfaces, sprites
and skies stay original. Model skins are sampled from a copy at the upscaled
resolution (4x; a view weapon fills much of the screen) in the opaque
and true-colour translucent model drawers. The 8-bit picture (`sw_texfilter 0`)
and everything with `r_upscaled 0` draw exactly as before. The surface cache
is sized at 80 bytes per screen pixel instead of 40 while it is on, and turning
it on or off rebuilds the cache, with no renderer restart. An animated texture
keeps its 2x block between frames; a frame without an upscaled copy fills it
from its 8-bit texels. The map's walls and skins are loaded and scaled
when the map loads (about 1.2 s more on base1), not on first sight, which
had tripled the 99th-percentile frame time. The 2x planes and skins are
drawn by the C code; the SSE2/AVX2/SSE4.1 paths (PRs #53-#57) still do
everything else, and with the option off nothing changes. Cost, `timedemo
demo1` at 2560x1440 on a 4-thread cloud machine (Xvfb, stand-in textures,
AVX2): about 50 fps off, the same as `main` and the same picture, and about
30 on; the 2x path has no SIMD version yet. On the owner's 2990WX, before
the SIMD pass and before loading moved to map load: 75 fps off, 58 on.

Menu and HUD art in the software renderer (`r_upscaled_pics 1`, true colour
only, [PR #67](https://github.com/isnotnullable/quake2-modern/pull/67)): every
scaled pic (menu, HUD, the console font and background) is drawn from its
upscaled file into the true-colour plane. A 4x file shrunk to the screen (the
8-pixel font at 3x on 1440p) is area-averaged, so no texel row is skipped and
thin strokes stay whole; a magnified one is bilinear. Both are weighted by
alpha and blended over what is under them. The 8-bit index stays the plain
blit's, and composing gives these pixels gamma only, so the HUD gets no damage
or powerup tint, as in 8-bit. The 16:9 console background
(`conback_wide.png`) isn't used yet: the software renderer stretches the
original's upscaled 4:3 one. With the option off, or in 8-bit, the picture is
unchanged (`timedemo demo1` identical to `main`).

Options and previews (`upscale-textures.ps1 -Gui`): a window, shared with the
cinematics tool (`tools/upscale-common`), sets the AI model (`realesrgan-x4plus`,
the anime and video models, or no AI for comparison), 2x or 4x files, an
unsharp mask, the grain, whether lettering comes from the original, the
contrast check, and the console background's size, which defaults to the
desktop's height (a whole multiple of 240 lines, e.g. 1920x1440 at 1440p, so
it isn't stretched up from 1280x960). Preview makes twelve samples (walls, a
crate, a sign, skins, a menu item, the font, the help screen, the console
background) with those settings, or one set per value of an option, and
opens a page that shows them side by side with the original. Each model's AI
outputs are kept, so changing a finish option only re-finishes. A quality pass on
real Real-ESRGAN previews found the models wash out the original's speckles
of colour (e1u1's blue-grey flecks on brown rust came out an even brown);
walls and skins left with under 70% of the original's colour spread now get
the colour back-projected the way the contrast check restores brightness.
Game-texture models can be picked too: three ONNX models trained on GTA V's
textures (4xTextures_GTAV_rgt-s, its dither variant, 4xTextureDAT2), run
with ONNX Runtime on the GPU (DirectML), and each kind of art (walls,
weapons, players and monsters, items, menu art) can use its own model.
They run in `q2onnx`, a small C program built with the 64-bit builds that
loads ONNX Runtime when it runs, so they need no Python; the tool downloads
ONNX Runtime with DirectML (25 MB) the first time one is picked.

### Examples

Screenshots from the owner's PC: OpenGL at 2560x1440, the original
textures on the left and **world graphics** plus **menu and HUD art** set to
"AI upscaled" on the right. These are screenshots only; the upscaled
textures themselves are never committed (they are made from id's game files
on each player's own machine). Each row is a 640x360 detail at 1:1, and the
links open the full screenshots.

| Scene | Original · AI upscaled (detail at 1:1) | Full screenshots |
|---|---|---|
| base1 window panel | ![glass](docs/ai-texture-examples/glass-detail.jpg) | [original](docs/ai-texture-examples/glass-original.jpg) · [AI](docs/ai-texture-examples/glass-ai.jpg) |
| Railgun (view weapon skin) | ![railgun](docs/ai-texture-examples/railgun-detail.jpg) | [original](docs/ai-texture-examples/railgun-original.jpg) · [AI](docs/ai-texture-examples/railgun-ai.jpg) |
| base2 rock and wall | ![water](docs/ai-texture-examples/water-detail.jpg) | [original](docs/ai-texture-examples/water-original.jpg) · [AI](docs/ai-texture-examples/water-ai.jpg) |
| Rocket launcher (view weapon skin) | ![rocket](docs/ai-texture-examples/rocket-detail.jpg) | [original](docs/ai-texture-examples/rocket-original.jpg) · [AI](docs/ai-texture-examples/rocket-ai.jpg) |
| Main menu (text from the original, smoothly scaled) | ![menu](docs/ai-texture-examples/menu-detail.jpg) | [original](docs/ai-texture-examples/menu-original.jpg) · [AI](docs/ai-texture-examples/menu-ai.jpg) |

What to look for: the rock and the weapon skins get crisp cracks, scratches
and the restored grit instead of blurred texels; the window emblem's edges
are sharp; the menu lettering keeps the original's letters while the
metal plates behind them are repainted. (These shots are from before the
lettering switched from Scale4x to smooth scaling, so their letters still
show pixel steps.)

## Sound

* **Missing sound effects** (the root cause): id's portable C 8-bit mixer
  indexed its volume table with `leftvol >> 11`, which is always 0, so every
  effect mixed as silence with `s_loadas8bit 1` (the default). The 1997 exe used
  the x86 asm version, which was correct. The index is now `>> 3`.
* **Lost menu sounds** on modern Windows: a small backward step in the reported
  play position was taken as a whole buffer wrap. Small backward steps are now
  ignored, and that history is reset whenever sound restarts (which used to
  silence everything after the intro cinematic).
* SDL plays id's mixer ring buffer on every platform. `s_khz 44` now really
  gives 44.1 kHz (id's code fell back to 11), and `s_khz 48` is accepted. The
  default is still 11.
* `s_debug 1` prints the mixer state once a second.
* **Output device:** Options > "sound device" picks the output device. It
  takes the place of id's "sound compatibility" option, which only switched
  DirectSound modes. "default" follows the system's default device, including
  when it changes. In the console, `s_devices` lists the devices and
  `s_device "<name>"` picks one (then `snd_restart`). If the chosen device is
  unplugged, sound restarts on the default; a saved name that is not present
  falls back to the default with a console note.
* The game still goes quiet in the background, as before.

## Input and modern defaults

### Input

* Keys are read by physical position (scancode), so the console key is the one
  under Esc on any keyboard layout.
* The mouse uses raw relative motion (no OS pointer acceleration). Mouse
  buttons 4 and 5 can be bound (`MOUSE4`, `MOUSE5`).
* Mouse turning is the same at every frame rate. id's code rounded each
  frame's movement, after `sensitivity`, down to a whole number; with input
  read every frame that made slow turns at a fractional sensitivity (0.5,
  1.5) shrink as fps rose, to nothing at 1000 fps. The fraction is kept now
  (PR #101). Mouse strafe and forward movement still go to the server as
  whole numbers, as in id's code.
* Enter confirms the quit screen, like Y.
* CD audio is not supported (the commands are accepted and ignored).
  Joysticks and controllers are not read yet (see the roadmap).

### Modern defaults

Applied once on top of an existing config and on fresh installs; after that
they are ordinary binds and cvars. `moderndefaults` in the console applies them
again.

* WASD movement, Space jumps, Ctrl or C crouches, Shift walks
* Mouse 1 fires, Mouse 2 jumps, wheel switches weapons, E uses an item, Q is next item
* Mouselook on (`freelook 1`), `lookspring 0`, `lookstrafe 0`, not inverted, `m_filter 0`
* Always run (`cl_run 1`), crosshair on, `fov 90` with Hor+
* Borderless fullscreen (`vid_fullscreen 2`) at desktop resolution (mode 25)

## Settings menus

Main menu > Options is a hub; Main menu > Video opens the video page
directly. The line at the bottom of the screen explains the option under
the cursor.

| Page | Options |
|---|---|
| Options | **preset** (Pure Q2, Modern), **game code** (id, Modern; only when the Modern game is installed and no other mod is loaded), then the pages below and "go to console" |
| Sound | effects volume, CD music, sound quality, sound device |
| Controls | mouse speed, always run, invert mouse, lookspring, lookstrafe, free look, crosshair, joystick, customize keys, reset defaults |
| Video | renderer (software, OpenGL, Vulkan), video mode, fullscreen, vsync (off, on, adaptive), frame rate limit (monitor refresh, no limit, 60 to 240), brightness, screen size; then the selected renderer's graphics: software: texture look (original 8-bit, true colour, dithered 8-bit), stipple alpha, water reflections, AI world graphics, AI menu and HUD art (these three in true colour); OpenGL and Vulkan: texture quality, water reflections, AI world graphics, AI menu and HUD art, sync every frame (`gl_finish`; in Vulkan it waits for the previous frame's fence), and for OpenGL only 8-bit textures (an OpenGL 1.x extension that GPUs since about 2004 lack; Vulkan has no paletted textures). A change to texture quality, 8-bit textures or the AI art restarts OpenGL or Vulkan when the page is left; the software renderer loads the map's AI textures as soon as world graphics is turned on. In software, turning on water reflections or either AI option switches the texture look to true colour, which they need |
| Cinematics | version (classic, HD remaster, AI upscaled), aspect ratio, smooth scaling, cross-fade frames; watch a cinematic: every `video/*.cin` found, played now with these settings (ends a game in progress) |
| Interface | menu and HUD size (automatic, 1x to 4x), widescreen view (Hor+ or id's Vert-), fps counter, railgun colour, subtitles, spinning logo (classic or smooth), objective compass (only when the Modern game is installed) |

Every page except Video applies a change at once. The Video page applies
everything when you leave it with Esc ("cancel" drops the changes, "undo
changes" goes back to the current settings); a change of renderer, of
OpenGL/Vulkan brightness or of the AI texture options restarts the renderer
and closes the menus, as id's video menu did. One video mode list now sets
both `sw_mode` and `gl_mode`, so switching renderers keeps the mode. id's
3Dfx and PowerVR entries are gone (their mini-drivers don't exist on modern
systems); `gl_driver` still works from the console.

### Pure Q2 / Modern preset

The preset sets the options below; the menu reads it back from them, so it
shows "custom" once any of them is changed on its own. Display settings that
only make the game run well on a modern PC (resolution, fullscreen, vsync,
frame rate, menu size, Hor+) are not part of it.

| cvar | Pure Q2 | Modern |
|---|---|---|
| `sw_texfilter` | 0 (original 8-bit) | 1 (true colour) |
| `r_upscaled` | 0 | 1 (AI world graphics, where made) |
| `r_upscaled_pics` | 0 | 1 (AI menu and HUD art, where made) |
| `cin_mode` | 0 (classic) | 1 (HD remaster; classic where it isn't installed) |
| `r_reflect` | 0 | left as it is (it costs speed) |
| `cl_railcolor` | 0 (id's blue) | left as it is |
| `cl_compass` | 0 | left as it is (off unless chosen) |
| `cl_subtitles` | 0 | left as it is (off unless chosen) |
| `m_smoothspin` | 0 (id's 15 frames, 10 a second) | 1 (the menu logo turns smoothly) |
| `cl_discord` | 0 (off) | 1 (Rich Presence; Join only if chosen, which shows as "custom") |
| `game` | id's `baseq2` | `modern`, only when that game is installed |

The Modern game code is a game folder named `modern` next to `baseq2` (see
[Modern game](#modern-game)).
The preset never switches away from a third-party mod. A change of game code
applies when a game is next started or loaded. `preset pure` and
`preset modern` do the same from the console. Gameplay extras that the plan
marks **Modern only** join this table as they are built.

### Start a multiplayer game

Multiplayer > start network server, reworked so a new player can follow it
(in Pure Q2 too; it changes how the page reads, not how the game plays):

* id's map list came from `maps.lst`, which lists only the campaign, so
  the deathmatch maps (`q2dm1` to `q2dm8`, in `pak1.pak`) never appeared.
  Every map in the game's folders and paks is now found and sorted into
  kinds: deathmatch arenas, campaign levels, capture the flag and other
  maps (only the kinds that have maps are shown). Names come from
  `maps.lst` and id's deathmatch names (The Edge, Tokay's Towers and so on);
  the status bar shows the map's file name.
* The game type comes first ("deathmatch: everyone against everyone",
  "cooperative: play the campaign together, up to 4 players") and picks
  the kind of map that suits it.
* Plainer names and a hint on every row: server name (the player's name
  instead of id's "noname"), match rules (id's "deathmatch flags"), start
  the server (id's "begin"), time limit in minutes, frag limit as kills to
  win.
* Fixes id's map list growing each time the page was opened after a start.
* **open router port** (yes by default, `net_upnp`): ask the router to open
  the server's port, so players outside your home can join; see
  [Hosting a multiplayer game](#hosting-a-multiplayer-game) (PR #68).

### Smooth menu logo (`m_smoothspin`)

The turning Quake logo beside the main menu is id's 15 small frames
(`m_cursor0` to `14`) at 10 frames a second, and the frames are not evenly
spaced: two steps (frames 3 to 4 and 9 to 10, into and out of edge-on) turn
it about 40 degrees, the rest 13 to 27, so its width jumps by up to 8 of its
22 pixels. With `m_smoothspin 1` (Modern) it turns at id's speed, one turn in
1.5 s, but at the display's frame rate: the frame nearest the current angle
is drawn squeezed sideways to that angle's width, placed to the real pixel.
The logo is nearly flat, so a squeezed view is close to the real one; the
width now changes by at most 1.5 pixels a frame at 60 fps. It works on the
classic and the AI-upscaled frames alike. The software renderer's stretched
pics now keep their see-through pixels (id's only stretched opaque ones).

## Modern game

Gameplay extras never go into id's game code: they live in a second game
library, the **Modern** game, in its own game folder `modern/` next to
`baseq2/`, loaded through the `game` cvar like a mod (Options > game code,
or the Modern preset). Its saves go to `modern/save/`.

* It is id's 3.21 game code (`game/`) compiled a second time with
  `Q2_MODERN` defined, plus `game_modern/`. `game/` calls the extras from
  three places, each inside `#ifdef Q2_MODERN` (`InitGame`,
  `SpawnEntities`, `G_SetStats`), and the Modern-only fields of
  `game_locals_t` are inside one too. The Pure game (`baseq2/`) compiles
  to the same machine code as before: checked object file by object file.
* With every extra off it plays like Pure. It sets the server cvar
  `modern 1`, so a server browser can tell it apart.

### Objective compass (`cl_compass 1`)

Off by default; single player and co-op only, never in deathmatch. Quake 2's
objectives are help-computer text with no position on the map, so the
compass points at the nearest exit that leads to a level this game hasn't
been to yet: a line at the top of the HUD ("exit: ahead, left", "exit:
behind", "exit: here"). An exit is every trigger that fires a
`target_changelevel` (or the changelevel's own spot when a button or relay
fires it). Levels visited are kept for the whole game and in its saves; when
every exit leads somewhere already visited the line goes away. It is a
per-player setting (in userinfo), so each co-op player chooses.

### Railgun trail colours (`cl_railcolor`)

Engine only, no game library change, so stock game libraries and mods keep
working; off (id's blue) in Pure Q2. Each player picks a colour in Options >
interface: classic, red, orange, yellow, green, cyan, violet, pink or white
(palette ramps, so it works in every renderer).

* The client sends its colour in its userinfo (`cl_railcolor`) and says it
  understands the engine's extensions with `cl_extensions 1`.
* The server sends every player's colour (`svc_railcolor`, an engine
  message after id's last one) only to clients with `cl_extensions`, so id's
  clients never receive it: the whole table when a client enters the game,
  and one player's colour when it changes.
* The client finds a `TE_RAILTRAIL`'s shooter as the player standing closest
  to where the trail starts (the gun), and draws it in that player's colour.
  Your own trails are always your colour.
* On servers that relay no colours (id's, other engines) every trail is
  drawn in your own `cl_railcolor`.
* A demo recorded on such a server holds `svc_railcolor` and plays back
  only in this engine.
* The trail's shape stays id's. A Quake 4-style restyle of the trail was
  proposed and rejected by the owner.

### Subtitles (`cl_subtitles`)

What is said, nothing more: the game's spoken sounds (announcements, radio,
prisoners, the Makron) and the cinematics. Off by default and off in Pure Q2.
The text is made on your own PC from your own game files by
[tools/subtitles](tools/subtitles) (a local speech-to-text model) and is
never stored here.

* `subtitles/sounds.txt` in the game folder: a sound's path, then its line.
  A spoken sound shows its line above the status bar for as long as it plays,
  when it is heard (a sound for everyone, your own, or one within about 1000
  units at normal attenuation); up to three lines at once.
* `subtitles/video/<name>.srt`: a cinematic's lines (SubRip), shown at the
  bottom while it plays, classic, HD or AI version alike.
* `subtitles_reload` reads the files again after you edit them.

## Mod installer

Installs multiplayer and single-player mods from the Mods page (Options,
then mods; hidden in Pure Q2) or the console. **Modern only.**

* The list is `mods/modlist.txt`, copied next to the game when it is
  built. For each mod: its name, game folder, a line about it, its licence,
  which expansion it needs (`needs xatrix` or `rogue`), other mods it
  depends on, and its files. Each file has up to four original links, one
  backup mirror, its size and SHA-256, and whether it is a zip (with the
  folder inside it that becomes the mod's game folder) or a single file. A
  mod with no checksummed file shows as "not available yet".
* Downloads run in the background over HTTPS (WinHTTP on Windows, the
  system's libcurl loaded at run time elsewhere), trying each link and then
  the mirror. A file whose SHA-256 doesn't match is refused, because the
  installer runs code (a mod's game library) from the internet and this
  keeps it to the exact files checked.
* Zips are unpacked with miniz (MIT, in `third_party/miniz`) into the
  mod's own game folder only: names that leave the folder, absolute paths
  and anything outside the chosen root are skipped. What was written is
  recorded in `<game>/q2m-installed.txt`; remove deletes only those files
  and refuses while the mod is being played.
* The Mods page lists every mod with its state (installed, not installed,
  needs The Reckoning or Ground Zero, not available yet); each mod's page
  has install (or cancel, with progress), play this mod (sets `game`, which
  applies when you next start or join a game), remove, and a way back to
  Quake 2.
* A mod marked `builtin` has its game library built here; `data` names a
  file it needs that you get elsewhere. id's Capture the Flag is the first:
  its game code (`ctf/` in id's source) is now built into `ctf/` with the
  game (two 3.19 build errors fixed: armour indexes and `is_quad` declared
  both static and extern; field offsets use `offsetof` for 64-bit, as in
  `game/`), and it is ready once id's CTF `pak0.pak` (maps, sounds, flags) is
  in `ctf/`. Tested as a dedicated server and a client on base1 (Linux).
* **Native 64-bit or bridged (the owner's rule, 2026-12-17).** A mod whose
  source is available under a licence compatible with this project gets its
  game library built as native 64-bit by CI, as Capture the Flag's already
  is. Only a mod that exists as an old binary-only 32-bit `gamex86.dll` is
  installed as that DLL and run through bridge32 (see
  [32-bit mods in a 64-bit engine](#32-bit-mods-in-a-64-bit-engine-bridge32)).
  Gloom is the first source mod to port; it was on hold until the x64
  regression ([PR #97](https://github.com/isnotnullable/quake2-modern/pull/97))
  finished, which it now has.
* Console: `mods` (list), `mod_install <id>`, `mod_remove <id>`,
  `mod_cancel`.
* [tools/mods/hash_mod.py](tools/mods/hash_mod.py) downloads a mod and its
  backup mirror (refused unless both are the same bytes), prints its size,
  SHA-256 and zip contents and the `file { }` block, and with `--add <id>`
  writes that block into the mod's entry in the list.

## Hosting a multiplayer game

Players outside your home can only reach a game you host if your router
forwards the server's UDP port (27910 by default) to your PC. Most people
have never set that up, so the game asks the router to do it, the way modern
games do:

1. **UPnP IGD.** The game finds the router on the local network (SSDP),
   reads its description, and asks it to forward UDP 27910 to this PC
   (`AddPortMapping`), then asks for its public address. WANIPConnection v1
   and v2 and WANPPPConnection routers are understood.
2. **NAT-PMP** (RFC 6886), if no UPnP router answered: Apple routers and
   most routers that speak PCP.

It starts when a game for more than one player is started (deathmatch,
co-op, or a dedicated server) and runs in the background, so the server
starts at once. The mapping is leased for an hour and renewed every half
hour while the server runs, and removed when the server stops or the game
quits; if the game crashes, the router drops it within the hour. A
single-player game never touches the router. The code is
[qcommon/net_portmap.c](qcommon/net_portmap.c), written for this project
(no library), IPv4 only.

A few seconds after you are in the game, a notice at the top of the screen
says what happened, in plain words (also printed to the console; `portmap`
prints it again, `portmap retry` asks the router again):

| What happened | What the notice says |
|---|---|
| The router opened the port | Others can join you at *public address*:27910, and the address for players on your own network |
| No router answered | UPnP is probably off: turn it on in the router, or forward UDP 27910 to *this PC's address* |
| The router said no | Forward UDP 27910 to *this PC's address* in the router's settings (with the router's error code) |
| Another PC on the network has the port | Host on another port (`+set port 27911`) or close the other game |
| The port opened, but the router's own address is private | There is a second router, or the internet provider shares one address between customers (CGNAT): players outside probably can't join; players on the same network can |
| This PC has a public address | Others can join at that address; allow Quake II through the firewall if asked |

The start-server menu has an **open router port** option (yes by default),
which sets `net_upnp`. Nothing is sent to any server outside your home
network: everything is between the game and your own router.

Testing without a router: [tools/portmap-test](tools/portmap-test) builds
the same code into a small program and runs it against a pretend router
(`mock_router.py`) in eight cases (UPnP opens it, CGNAT, refused, port
taken, permanent leases only, chunked replies on a PPP router, NAT-PMP, no
router), plus lease renewal; `tools/portmap-test/run.sh` on Linux.
`tools/portmap-test/router-test.ps1` checks a real router from Windows: it
runs a dedicated server and reads the mapping back through Windows' own UPnP
client. It runs the server hidden and reads its `qconsole.log`, cut back
afterwards (it was written before PR #65 fixed the dedicated server stopping
when its stdin isn't a console).

## New and changed cvars

All are saved to `config.cfg` unless noted.

| cvar | default | meaning |
|---|---|---|
| `vid_fullscreen` | 2 | 0 windowed, 1 exclusive, 2 borderless |
| `sw_mode` / `gl_mode` | 25 with modern defaults | modes 10 to 25 and -1 added (see [Widescreen modes](#widescreen-modes)) |
| `r_customwidth`, `r_customheight` | 1920, 1080 | size for mode -1 |
| `sw_keepaspect` | 1 | software: bars instead of stretching when scaling |
| `vid_vsync` | 0 | 0 off, 1 on, 2 adaptive (both renderers) |
| `vid_maxfps` | -1 | frames drawn per second: -1 monitor refresh, 0 no limit, N |
| `cl_async` | 1 | 1 draw frames independently of moves sent; 0 id's single rate |
| `cl_maxfps` | 90 | moves sent per second (unchanged; also the frame cap with `cl_async 0`) |
| `scr_showfps` | 0 | frame rate counter |
| `sw_simd` | -1 | software: SIMD for the hottest loops, the same pixels as C: -1 = the fastest this CPU has, timed at start-up (the console shows the pick); 0 = C; 1 = SSE2, with SSE4.1 for the fill and model skins where the CPU has it; 2 = AVX2 (1 without it) |
| `sw_texfilter` | 0 | software: 1 = true-colour, GL-like look; 2 = ordered-dither smoothing |
| `sw_lightcurve` | 1 | software true colour: 1 = walls and models drawn with OpenGL's maths (`gl_modulate`, shadedots, intensity 2; models with perspective-correct skins at OpenGL's texture size, and OpenGL's roll); 0 = the colormap's brighter curve and the classic affine model skins |
| `sw_threads` | 0 | software: render threads; 0 = every logical CPU (up to 32), 1 = single-threaded, N = N (up to 64) |
| `sw_threadaffinity` | 0 | software: CPU placement, 0 auto ... 5 (see [Multithreading](#multithreading-sw_threads-sw_threadaffinity-sw_maincore)) |
| `sw_maincore` | -1 | software: main thread core; -1 auto (fastest), -2 not pinned, N = logical CPU |
| `sw_threadspin` | 0 | software: microseconds render threads spin between batches before sleeping; 0 = sleep at once |
| `sw_profile_auto` | 0 | software: N-second profile when a map starts (not saved) |
| `cl_horplus` | 1 | Hor+ field of view on widescreen |
| `scr_uiscale` | 0 | UI scale; 0 = automatic, 1 = original size, N = N times |
| `cin_mode` | 0 | 0 classic, 1 HD remaster, 2 AI upscaled |
| `cl_compass` | 0 | Modern game: objective compass (userinfo) |
| `cl_railcolor` | 0 | railgun trail colour: 0 id's blue, 1 red, 2 orange, 3 yellow, 4 green, 5 cyan, 6 violet, 7 pink, 8 white (userinfo) |
| `cl_subtitles` | 0 | subtitles for spoken sounds and cinematics (see [Subtitles](#subtitles-cl_subtitles)) |
| `m_smoothspin` | 0 | 1 = the main menu's turning Quake logo turns at the display's frame rate (see [Smooth menu logo](#smooth-menu-logo-m_smoothspin)) |
| `cl_extensions` | 1 | userinfo flag: this client understands the engine's extra server messages (read-only) |
| `cin_hdpath` | "" | folder of the remaster's `.ogv` files (overrides the Steam search) |
| `cin_keepaspect` | 1 | cinematics keep their aspect ratio |
| `cin_smooth` | 1 | bilinear cinematic scaling |
| `cin_blend` | 1 | cross-fade cinematic frames |
| `r_reflect` | 0 | 1 = water reflects the room above it, in every renderer (software: with `sw_texfilter 1`); see [Water reflections](#water-reflections) |
| `r_reflect_scale` | 0.5 | size of the reflection image as a fraction of the view |
| `r_upscaled` | 0 | OpenGL and Vulkan: 1 = AI-upscaled world textures, skins, sprites, skies; software with `sw_texfilter 1`: near walls at 2x, model skins at 4x |
| `r_upscaled_pics` | 0 | 1 = AI-upscaled menu, HUD and console pics (software: with `sw_texfilter 1`) |
| `vid_ref` | soft | renderer: `soft`, `gl` or `vk` (Vulkan) |
| `vk_device` | -1 | Vulkan: GPU number from the console list; -1 prefers a discrete GPU |
| `vk_validation` | 0 | Vulkan: Khronos validation layer, needs the Vulkan SDK (not saved) |
| `vk_speeds` | 0 | Vulkan: frame timing breakdown every 200 frames (not saved) |
| `s_khz` | 11 | 44 and 48 now work |
| `s_debug` | 0 | mixer diagnostics once a second (not saved) |
| `s_device` | "" | sound output device name; "" = system default |
| `test_label` | "" | for automated test runs: draws the text and the renderer in the top-right corner on every frame (not saved) |
| `test_background` | 0 | for automated test runs, command line only (not saved): 1 = borderless window at `vid_xpos`,`vid_ypos` that never takes focus, is never raised and never grabs the mouse; 2 = the same but hidden (timedemos). Test runs don't write `config.cfg` |
| `bench_out` | "" | test builds only (`Q2_TEST_TOOLS`; not in releases, nor are `bench_demo`, `bench_quit`, `bench_shots` and the `capture_*` cvars): with a timedemo, the JSON results file to add the run to (see `tools/benchmark`) |
| `bench_demo` | "" | the demo's name, recorded in the results |
| `bench_quit` | 0 | 1 = quit when the timedemo ends or fails |
| `bench_shots` | "" | timedemo frame numbers to save a screenshot at, such as `100,500` (image checks between builds; not saved) |
| `capture_fps` | 100 | `capture`: frames of game time a second (see [tools/rendertest](tools/rendertest)) |
| `capture_send` | "" | `capture`: host:port of `rtcompare`, which compares the renderers frame by frame |
| `capture_cmd` | "" | `capture`: a command (an encoder such as ffmpeg) to pipe the raw RGB frames into |
| `capture_frames` | 0 | `capture`: stop after this many frames (0 = the whole demo) |
| `capture_quit` | 0 | 1 = quit when the capture ends, also when an error ends it (a missing demo or map) |
| `capture_seed` | 1 | `capture`: seed of the client effects' random numbers |
| `r_capture` | 0 | set by `capture`: the renderer keeps each finished frame for reading back (not saved) |
| `sv_bridge32` | 0 | 64-bit builds with bridge32: in the game folder that has a game library (the mod's, else baseq2), 1 = run `gamex86.dll` (32-bit) through bridge32 even when a native game library is there; 0 = the native one first, `gamex86.dll` when there isn't one. Takes effect on the next map (not saved) |
| `cl_discord` | 0 | Discord: 0 off, 1 Rich Presence, 2 also Join and Ask to Join, 3 "Join game" and "Get Q2 Modern" buttons instead (see [Discord integration](#discord-integration)) |
| `cl_links` | 1 | registers the `q2modern://` link that invite pages open (see [Invite links](#invite-links-and-the-friend-download)); 0 removes it |
| `cl_discord_appid` | `1582584593607819356` | Discord application id (the project's "q2-modern" application; not saved); empty turns the Discord code off |
| `cl_discord_address` | "" | Discord: public `ip[:port]` to offer for Join when hosting |
| `net_upnp` | 1 | when hosting for more than one player, ask the router to open the server's port (UPnP / NAT-PMP); 0 = never (see [Hosting a multiplayer game](#hosting-a-multiplayer-game)) |
| `net_upnp_ssdp`, `net_natpmp_gw` | "" | testing: send UPnP discovery to this `ip:port`, or use this NAT-PMP gateway, instead of the real router (not saved) |
| `r_jobs_ms` | 0 | set by the software renderer each frame: time its threads worked in the last view (read by the benchmark; not saved) |

Commands: `capture <demo> [<out prefix>]` (test builds only, not in releases; plays a demo frame-exactly at `capture_fps` frames of game time a second and reads every frame back; see [tools/rendertest](tools/rendertest)), `setviewpos x y z [pitch yaw [roll]]` and `hurt [damage]` (cheats for scripted test scenes; `viewpos` prints the current spot as a `setviewpos` line), `wait N` (wait N frames), `waitready` (wait until the map is loaded and the player is in it), `moderndefaults` (apply the modern defaults again), `subtitles_reload` (read the subtitle files again), `mods`, `mod_install <id>`, `mod_remove <id>`, `mod_cancel` (the [Mod installer](#mod-installer)), `preset pure|modern` (apply the [Pure Q2 / Modern preset](#settings-menus); `preset` alone says which one the current settings match), `s_devices` (list sound output devices), `portmap` (where others can join a game you host; `portmap retry` asks the router again), `sw_profile [seconds]` (software renderer profile to `swprof.txt`), `gamebench <frames> [file [dumpfrom]]` (time the game code on a scripted run and checksum the world each frame; see [32-bit mods](#32-bit-mods-in-a-64-bit-engine-bridge32)), `discord_accept` / `discord_decline` / `discord_status` (Discord Ask to Join requests and state), `invite` (copy a join link for the current game), `gamedata [find]` (the Quake 2 folder in use; `find` searches again at the next start).
Command line: a command starts at an argument that begins with `+` and runs
to the next argument that begins with `+`, or with `-` and a letter. id's
parser also cut it at any `+` or `-` inside an argument, so a path such as
`out/demo1-soft` or a value such as `+set sw_simd -1` was cut short.

## Known limitations

* Releases are Windows only ([latest](https://github.com/isnotnullable/quake2-modern/releases/latest)); other builds come from the Artifacts of CI runs on `main`. The first release, r490, was the 32-bit build; later ones are the 64-bit build with bridge32.
* Releases r490, r496 and r513 let a server a player joins run a program on
  the player's PC (`capture_cmd`) and write files at any path (`capture`,
  `bench_out`). Release builds leave these test tools out from r521 on
  (PR #102); players on an older release should update. Local and CI builds
  keep the tools, so the same holds for them: join only servers you trust
  with one. Servers can still
  send other console commands, as in id's game.
* The software renderer is about 20% slower in the 64-bit Windows build
  than in the 32-bit one on the owner's 2990WX (demo1 227 against 288 fps),
  whatever the SIMD level or thread count; the cause isn't found yet
  ([regression results](tools/regression/results/2026-12-19-2990wx.md)).
  OpenGL is about the same and Vulkan 35 to 42% faster. Mods run through
  bridge32 cost more CPU in the game code than native (see below).
* The 64-bit build fetches bridge32 at its PR #53 (`06d07a6`, 2026-12-22, set in `CMakeLists.txt`; PR #103 moved it from its PR #43, pinned in PR #92): its 1.0 candidate with the write limits bridged mods now run under. bridge32 has no 1.0 tag yet and still reports itself as 0.1.0; the pin moves to the tag once there is one. The 2.6x to 3.1x game-code cost measured on the owner's PC was with the older PR #17 commit; on the new one a cloud container measures 2.1x to 2.4x.
* Bridged 32-bit mods that use Winsock (`wsock32.dll`), such as the
  original Action Quake 2 (TNG 2.81) DLL, stop at startup: the pinned
  bridge32 has Winsock only as an optional add-on, which this build doesn't
  enable yet (see [real mods](#32-bit-mods-in-a-64-bit-engine-bridge32)).
* Bridged 32-bit mods: an engine error raised in the middle of a game call
  (a bad configstring index and the like; `gi.error` itself is handled) leaves
  the emulator without unwinding it. Mods that start their own threads aren't
  supported, because bridge32 runs a guest single-threaded.
* The weapon model uses the wider Hor+ FOV, so it looks a little smaller on 21:9.
* No CD audio, no controller support yet.
* Hosting: the router port is opened by UPnP or NAT-PMP only (IPv4). Behind
  carrier-grade NAT or a second router, or with UPnP off, players outside
  your network can't join unless the port is forwarded by hand; there is no
  hole punching or relay yet.
* macOS is built in CI but untested on real hardware.
* The old `linux/` X11/SVGALib backends are not maintained; Linux uses SDL3.
* Discord: no friends list in the game (Discord grants that only to apps it
  approves, or through its proprietary SDK); invites are sent from
  Discord's own app. On macOS, Join works only while the game is running.
  Not yet checked against the real Discord app.
* Invite links: the `q2modern://` link isn't registered on macOS (no app
  bundle), so there the page's `connect` line is the way in. The release
  zip is Windows only. The address shared is the server's public
  `ip:port`, as with Discord's Join.

## Project activity

This project is also a test of what AI can do on a real codebase, and of how
much it matters that a person is there to steer it. Every commit here was
written by an AI model; the owner tests on their own PC, gives feedback in the
project's chat and makes the calls on scope and look.

### With the owner and alone

![Commits written per hour on main, split by whether the owner was giving feedback](docs/activity/with-owner-vs-alone.svg)

From the first commit on `main` (2026-12-14 17:17 UTC) to 2026-12-16 17:00
UTC, split by whether the owner was writing to the AI at the time. A "with the
owner" period starts at one of the owner's messages in the project and runs on
while the next one comes within 45 minutes, plus 30 minutes after the last
(time for the AI to act on it). The rest, nights and stretches when the owner
was away, is "alone". Commits are counted by when they were written, pull
requests by when they merged, and lines changed are those of the merged pull
requests, leaving out vendored code (`third_party/`), images and data files.

| | Hours | Commits written | Per hour | PRs merged | Per hour | PR lines changed | Per hour |
|---|---:|---:|---:|---:|---:|---:|---:|
| With the owner | 19.1 | 237 | 12.4 | 65 | 3.4 | 37,374 | 1,957 |
| AI alone | 28.6 | 40 | 1.4 | 13 | 0.45 | 6,008 | 210 |

With the owner giving feedback, the AI got about nine times as much done per
hour, by every measure. What the numbers show period by period
([docs/activity/periods.csv](docs/activity/periods.csv)):

* **Left alone, work runs down and stops.** Each thread of work finishes what
  it was asked for and then waits for the owner. The first night (10.4 hours)
  still gave 22 commits and 6 pull requests, all on the one task with a clear
  goal and a benchmark to check against: the software renderer's SIMD and
  threading work (PRs #52 to #57). The second (11.8 hours) gave 9 commits and
  4 pull requests (#73, #84 to #86), mostly finishing what was already open.
  Four of the shorter gaps, about an hour each, gave nothing at all.
* **With the owner, there's more to do and it's the right thing.** New work
  starts when the owner asks for it: every item on the [plan](#plan) was
  asked for or approved by the owner in those messages, and so were the scope rule,
  the Pure Q2 / Modern split and calls such as no aim assist on controllers.
  Bugs that only show on a real PC were found by the owner on it (the
  silent sound after the intro cinematic, `sw_texfilter` ignored in
  `config.cfg`, a test run hung while saving a screenshot) and fixed within
  the hour.
* **Some of the "with the owner" count is earlier work landing.** A pull
  request finished overnight often merged once the owner was back and had
  tested it, so pull requests by merge time lean towards the owner's hours;
  commits by the time they were written don't, and show the same gap.

How it's made: `python3 scripts/activity_modes.py --messages <owner messages
csv> --until 2026-12-16T17:00Z`, where the CSV's first column is the UTC time
of each of the owner's messages in the project. Only the periods made from
them are in the repository ([docs/activity/periods.json](docs/activity/periods.json)),
not the messages; without `--messages` the script reuses those periods. Like
the chart below, it's a snapshot, not redrawn with every commit.

### The first day

![Commits per hour on main, UTC](docs/commits-per-hour.svg)

A one-off, single-day view: the first full day of work on `main`, from the
start of the repository (2026-12-14 17:17 UTC) to the end of the owner's day
(2026-12-15 05:00 UTC), counted per hour (UTC); hover a bar for its count.
The shaded stretch is the start of the owner's night, a test of what gets
done while they're asleep. The hourly numbers are in
[docs/commits-per-hour.csv](docs/commits-per-hour.csv), the shaded period in
[docs/commit-markers.json](docs/commit-markers.json). It's a fixed snapshot,
not redrawn with new commits; `python3 scripts/commit_rate.py 2b298d0 --until
2026-12-15T04:59:59Z` reproduces it (`2b298d0` is `main` at the end of that
day, so commits from branches merged later don't count).

Over the whole night (2026-12-15 03:04 to 13:55 UTC), 32 commits landed on
`main`, including 7 merged pull requests: SIMD (SSE2, SSE4.1 and AVX2) span
drawing, surface-cache fill and model skins in the software renderer, model
triangle setup on every thread, faster thread hand-off between job batches,
multiplayer demos as timedemos, and benchmark results from the 2990WX with the
stress demo. The last of them merged at 06:03 UTC, after the chart's day ends;
nothing more landed until the owner was back.

## History

| build | change |
|---|---|
| v1 | CMake build, borderless fullscreen, widescreen modes, Hor+, software performance pass |
| v2 to v5 | 2048 px crash fix, menu sound fix, cinematic aspect and smoothing, sharp UI scaling, modern defaults, ordered-dither texture filter (now `sw_texfilter 2`) |
| v6 | sound kept working after cinematics (jitter history reset) |
| v7 | `sw_texfilter` works from cfg files; menu option |
| v8 | the real cause of missing sound: the C mixer's volume table index |
| PR #2 | SDL3 platform layer; 64-bit macOS/Linux; CI |
| PR #1 | HD remaster and AI-upscaled cinematics |
| PR #4 | sound output device selection; Enter confirms quit |
| PR #7 | id's 3.20 and 3.21 fixes; version string with build id |
| PR #5 | fix "Bad modeltype" after switching renderer mid-game |
| PR #9 | HD/AI cinematic timing with skipped frames |
| PR #12 | docs for the cinematic timing fix and upscale pipeline |
| PR #3 (v9 to v20) | true-colour, GL-like software renderer; multithreaded, CPU-topology-aware; main thread on the fastest core; built-in profiler |
| PR #14 (v22) | true colour: translucent edges no longer hide sprites; tint pass only when tinted |
| PR #15 | threaded true-colour particles, faster scaled HUD blits, `test_label` |
| PR #6 | AI-upscaled textures (OpenGL) and an AI-extended 16:9 console background, made locally |
| PR #16 | docs refresh against `main` |
| PR #17 | CI: macOS upload retry, one run per branch, macOS on `main` only |
| PR #18 | cinematics upscale script runs under Windows PowerShell 5.1 |
| PR #19 | AI menu and HUD art: original kept where the AI reads worse |
| PR #21 | AI menu and HUD art: text-safe Scale4x hybrid |
| PR #22 | AI textures: lost grain restored, originals kept where the AI invents content |
| PR #20 | `test_background` for automated test runs; README renderer comparison |
| PR #23 | software true colour: glass unlit, like GL |
| PR #24 | AI menu and HUD art: small and dim lettering kept legible |
| PR #25 | 16:9 console background step back to GPU sampling |
| PR #37 | AI textures: grit on plain surfaces (synthesised fine grain), skins padded along their UV islands |
| PR #8 | uncapped frame rate (draw rate separate from move rate), `vid_vsync`, fps counter |
| PR #13 | Vulkan renderer `ref_vk` (PRs #10 and #11 were closed and redone as #13 and #12) |
| PR #26 | ROADMAP.md folded into this file |
| PR #27 | renderer parity (translucent surfaces, particle size, true colour under water); scripted test scenes |
| PR #28 | test scenes: `waitready`, `wait N` counts real frames |
| PR #29 | water reflections in OpenGL and Vulkan (`r_reflect`) |
| PR #30 | test scenes: every frame drawn under `fixedtime` |
| PR #31 | water reflections in the software renderer |
| PR #32 | water reflections: the water test looks below the middle of the surface |
| PR #33 | benchmark mode: results files, charts, optional upload |
| PR #34 | README: water reflection shots from all three renderers |
| PR #35 | Vulkan: round particles at OpenGL's point size |
| PR #36 | benchmark fixes from the first Windows run |
| PR #38 | benchmark: every CPU counted from the 32-bit build; timedemo frames under 1 ms |
| PR #40 | software: translucent water and models on every thread |
| PR #41 | software: the sky on every thread |
| PR #43 | benchmark: each frame split into view, present and threaded work |
| PR #44 | docs: AI-upscaled textures work in Vulkan too |
| PR #45 | docs: stale pass; first benchmark results |
| PR #46 | macOS build fix: prototypes for `r_main.c` functions used by `r_mirror.c` |
| PR #47 | 16:9 console background: sides mirrored from the original's own edge, no seam |
| PR #48 | Discord Rich Presence, Join and Ask to Join over local IPC, no Discord SDK (`cl_discord`, off by default) |
| PR #49 | settings menus and the Pure Q2 / Modern preset; Modern game with the objective compass; railgun colours; subtitles; mod installer; start server page |
| PR #50 | benchmark: multiplayer demos run as timedemos |
| PR #51 | docs: commits-per-hour chart |
| PR #52 | software: model triangle setup on every thread |
| PR #53 | software: SSE2 and AVX2 span drawer, AVX2 frame compose |
| PR #54 | software: AVX2 surface-cache fill and model skins |
| PR #55 | benchmark: 2990WX results with the stress demo |
| PR #56 | software: faster thread hand-off between job batches |
| PR #57 | software: SSE4.1 fill and model skins for Zen+ and Bulldozer |
| PR #58 | software: AI-upscaled walls and skins at 2x |
| PR #59 | docs: AI-upscaled texture examples (screenshots) |
| PR #60 | benchmark charts: clear titles, captions and order |
| PR #61 | AI menu art: smooth lettering; software: 4x model skins |
| PR #62 | AI walls and skins with lettering: text-safe |
| PR #63 | software: thread-scaling chart; 64-bit Windows fixes |
| PR #64 | AI menu font: sharp outlines; GL: early image loads |
| PR #65 | bridge32: 32-bit gamex86.dll mods in a 64-bit engine; gamebench |
| PR #67 | software: AI menu, HUD and console art in true colour |
| PR #68 | hosting without port forwarding (UPnP / NAT-PMP) |
| PR #69 | docs: short README, detailed guide in `docs/DETAILS.md` |
| PR #70 | docs: known limitations for the 64-bit build and bridged mods |
| PR #71 | AI cinematics at any output size, desktop resolution by default |
| PR #72 | software: true-colour walls lit as OpenGL lights them |
| PR #74 | software: true-colour models lit as OpenGL lights them |
| PR #75 | AI texture tool: options window and previews |
| PR #76 | software: macOS arm64 build fixed |
| PR #77 | software: true colour rounds to nearest, as GPUs do |
| PR #78 | software: wall light at texel centres, as OpenGL |
| PR #79 | software: models drawn as OpenGL draws them |
| PR #80 | texture tool: game-texture models in C (`q2onnx`), no Python |
| PR #81 | builds pin real-world behaviour instead of "undefined behaviour" |
| PR #82 | Discord: the project's application id as the default |
| PR #83 | 16:9 console background: sides from patches of the original's grain, no mirror |
| PR #84 | renderer test suite: first full run on the GTX 1080 Ti |
| PR #85 | Vulkan: the one-shot command buffer reused (long captures ran out of memory) |
| PR #86 | same software frames on every platform (own trig maths, no FMA, fixed entity order) |
| PR #66 | renderer test suite: frame-exact `capture`, `rtcompare`, 20 demos; software: right-edge model race fixed |
| PR #73 | upscalers: settings window and previews; cinematics look options |
| PR #87 | docs: Renderer fixes, one list of every fix to how a renderer draws |
| PR #88 | docs: reorganised to tell the project's story (status and plan at a glance, Done grouped by area); project activity with the owner and alone |
| PR #89 | software: crash in models' perspective-correct skins fixed (Windows) |
| PR #91 | invite links, the friend download, and game data found on first run |
| PR #92 | 64-bit build: bridge32 at its 1.0 candidate (PR #43), bridged game code about a third faster |
| PR #95 | real 32-bit mods through bridge32: Gloom runs, Action Quake 2 needs Winsock; `gamebench` player gets an `ip` key |
| PR #96 | Windows release is the 64-bit build with bridge32 |
| PR #98 | docs: stale pass; Q2 Modern x64-first, mods with source built native 64-bit, renderer goal of zero differing pixels, x64 regression and native Gloom in progress |
| PR #99 | CI checks that every commit is dated in UTC; bridge32 pinned on its rewritten history |
| PR #97 | x64 is the Windows build; full regression of the 64-bit build; 64-bit fixes: find handle, saves after `game.dll` moves, game errors; 32-bit saves refused; `tools/regression` |
| PR #100 | docs: r513, the fixed 64-bit release |
| PR #101 | mouse turning the same at every frame rate (the fraction after `sensitivity` kept) |
| PR #102 | release builds leave out the test tools (`capture`, `capture_*`, `bench_out`) that a server could reach; `-DQ2_TEST_TOOLS` |
| PR #104 | release r521, the first without the test tools; docs name it |
| PR #103 | 32-bit mods load safely: a mod's own `gamex86.dll` runs by default, bridged mods write only in their own folder and never a program file, bad edict counts are game errors; bridge32 at its PR #53 |
| PR #105 | release r527, with PRs #101 and #103; docs name it |

Commits made with an AI model are authored as
`isnotnullable (<model> <version>)` and carry a `Timestamp:` trailer in UTC to
the millisecond. Every commit is listed in the [Changelog](#changelog) below.

## Changelog

One entry per commit on `main`, newest first. Times are UTC. A merged pull
request is one entry, with the commits it brought in listed under it.

How to add entries: every commit or pull request that lands on `main` adds its
own entry at the top of this list in the same change. Its own hash isn't known
yet, so write `pending`. The next change to this file replaces `pending` with
the real hash (for a pull request, the merge commit's).

Authors: `isnotnullable (<model> <version>)` is a change made with an AI
model; plain `isnotnullable` is a manual change by the owner. Pull requests
are merged locally with `git merge --no-ff`, authored
`isnotnullable (<model> <version>)`, in UTC. (The merges of PRs #1, #2, #4,
#5, #7 and #9 were first made through GitHub, which stamped them in a local
time zone; they were re-authored in UTC with the same content.) GitHub's merge
button, and its merge API without a `Time-Zone` header, stamp the merging
browser's time zone, so it isn't used: merge with `git merge --no-ff` under
`TZ=UTC` (PowerShell: `$env:TZ = 'UTC'`) and push. CI's `Commit dates in UTC`
job fails on any commit whose author or committer date isn't `+0000`.

- **`pending`** · 2026-12-24 · isnotnullable (Opus 5.5) · PR #105, release r527
  [r527](https://github.com/isnotnullable/quake2-modern/releases/tag/r527),
  published by `release.yml` from `d778d84`: 32-bit mods load by default and
  are kept to their own folder (PR #103), mouse turning the same at every
  frame rate (PR #101); still without the test tools (its `quake2.exe` has
  none of `capture_cmd`, `capture_send`, `bench_out`); docs name it.
  - `pending` isnotnullable (Opus 5.5): Docs: r527, with the 32-bit mod and mouse fixes

- **`d778d84`** · 2026-12-22 · isnotnullable (Opus 5.5) · merge of PR #103
  32-bit mods load safely (code review issues 2 to 4). A mod folder with only
  `gamex86.dll` runs it through bridge32 by default: the game comes from the
  first folder that has one, native first there (`gamex86.dll` first with
  `sv_bridge32 1`), instead of baseq2's native `game.dll` winning. A bridged
  mod can write only in its own game folder and never a program file. A bad
  `num_edicts` or client pointer from a bridged mod is a game error instead
  of a write past the edict mirror. bridge32 pinned at its PR #53. The
  regression script also runs a mod folder with the default setting.
  - `43c8076` isnotnullable (Opus 5.5): Merge main (PRs #101, #102, #104) into the branch; docs: their hashes
  - `9b5dd31` isnotnullable (Opus 5.5): Docs: 32-bit mods load safely; bridge32 at its PR #53
  - `6b13524` isnotnullable (Opus 5.5): 32-bit mods: the mod's own gamex86.dll loads; bridged mods held in check

- **`959d4e6`** · 2026-12-22 · isnotnullable (Opus 5.5) · merge of PR #104, release r521
  [r521](https://github.com/isnotnullable/quake2-modern/releases/tag/r521),
  published by `release.yml` from `4d1b9e4`: the first release without the
  test tools a server could reach (its `quake2.exe` has none of
  `capture_cmd`, `capture_send`, `bench_out`); docs name it and tell players
  on r490, r496 and r513 to update.
  - `735c7f1` isnotnullable (Opus 5.5): Docs: r521, the release without the test tools

- **`4d1b9e4`** · 2026-12-22 · isnotnullable (Opus 5.5) · merge of PR #102
  Release builds leave out the engine's test tools: `capture` and its
  `capture_*` cvars and the timedemo results file `bench_out` (with
  `bench_demo`, `bench_quit`, `bench_shots`). A server can stuff console
  text, so in r490, r496 and r513 it could run a program on a player's PC
  through `capture_cmd` and write files at any path through `capture` and
  `bench_out`. CMake's `Q2_TEST_TOOLS` (on by default) builds them;
  `release.yml` turns it off and checks `quake2.exe` has none of their names.
  - `7ba0504` isnotnullable (Opus 5.5): Release builds leave out the test tools a server could reach
  - `e681ab1` isnotnullable (Opus 5.5): Merge main (PR #101) into the test tools branch; docs: PR #101's hashes

- **`8915bd0`** · 2026-12-22 · isnotnullable (Opus 5.5) · merge of PR #101
  Mouse turning no longer depends on frame rate: the movement scaled by
  `sensitivity` was rounded down to a whole number every frame, so slow
  movement at a fractional sensitivity turned less at high frame rates
  (none at all at 1000 fps for one count a frame at 0.5). It is kept as a
  fraction now. Issue 5 of the 2026-12-22 code review.
  - `47755b8` isnotnullable (Opus 5.5): Mouse: keep the scaled fraction, so turning doesn't depend on frame rate
  - `eac9c5b` isnotnullable (Opus 5.5): Docs: mouse fix (PR #101)

- **`576b313`** · 2026-12-19 · isnotnullable (Opus 5.5) · release r513
  [r513](https://github.com/isnotnullable/quake2-modern/releases/tag/r513),
  the 64-bit release with the x64 regression's fixes (r496 crashed on about
  one map load or save in three), published by `release.yml`; docs name it.
  - `89da5b7` isnotnullable (Opus 5.5): Docs: r513, the fixed 64-bit release

- **`e775c22`** · 2026-12-19 · isnotnullable (Opus 5.5) · merge of PR #97
  Q2 Modern is 64-bit: CI's Visual Studio build is x64 (with bridge32)
  next to the 64-bit MinGW build; the 32-bit MinGW build is kept compiling
  but not shipped. The full regression of the x64 build against the 32-bit
  one on the owner's PC ([results](tools/regression/results/2026-12-19-2990wx.md)):
  software and Vulkan pixel-identical on every frame of 20 demos, OpenGL
  within one colour level, game code matching on every frame native and
  bridged. Fixed for 64-bit Windows, all found by it: `Sys_FindFirst` cut
  its handle to 32 bits (a crash in one map load or save in three); a save
  failed to load when `game.dll` moved (ASLR); an error in game code could
  kill the process (the game was freed before `longjmp` unwound its frames).
  `sw_profile` keeps full 64-bit addresses; a 64-bit game refuses 32-bit
  saves even from a build made the same day; `tools/regression` runs the
  whole check. Open: software is about 20% slower on x64.
  - `ed2758d` isnotnullable (Opus 5.5): x64 is the Windows build: Visual Studio CI builds x64
  - `c41eabc` isnotnullable (Opus 5.5): 64-bit saves refuse 32-bit ones; tools/regression
  - `a81175e` isnotnullable (Opus 5.5): Win64: Sys_FindFirst keeps the whole _findfirst handle
  - `9ecf90e` isnotnullable (Opus 5.5): tools/regression: runs under Windows PowerShell 5.1
  - `6515482` isnotnullable (Opus 5.5): tools/regression: every run silent
  - `aab4e5a` isnotnullable (Opus 5.5): Win64: saves load when game.dll moves; game errors don't kill the process
  - `92f32ec` isnotnullable (Opus 5.5): bridge32 pin: 045b675, the same PR #43 tree after bridge32's rewrite
  - `1559175` isnotnullable (Opus 5.5): Merge main (PR #99); docs: the x64 regression results

- **`d2b1f05`** · 2026-12-18 · isnotnullable (Opus 5.5) · merge of PR #99
  CI job `Commit dates in UTC` fails on a commit not dated `+0000`; the
  changelog says how to merge in UTC. bridge32's history was rewritten so
  every commit is dated in UTC, which changed its hashes: the 64-bit build
  now fetches its PR #43 as `045b675` (same code as before), and the docs
  name the new hashes.
  - `0552a09` isnotnullable (Opus 5.5): Commit dates in UTC: CI check; bridge32 pin on its rewritten history

- **`6fb0a6e`** · 2026-12-17 · isnotnullable (Opus 5.5) · invite page live
  The owner switched GitHub Pages on; the site and invite page are live.
  - `6fb0a6e` isnotnullable (Opus 5.5): Docs: the invite page is live

- **`2da83fb`** · 2026-12-17 · isnotnullable (Opus 5.5) · merge of PR #98
  Docs: full stale pass. Q2 Modern is 64-bit first (bridge32 only for binary-only 32-bit
  mods); the rule that mods with source are built native 64-bit by CI;
  the full x64 regression (PR #97) and the native Gloom port (on hold)
  as in progress; the renderer goal is exactly zero differing pixels, with
  PRs #93, #94 and #97 under open pull requests; AQ2's Winsock block is a
  bridge32-side issue, and bridge32 has moved past the pinned commit; the
  Quake 4-style railgun restyle rejected; GitHub Pages and the Discord bot
  still to switch on.
  - `4433939` isnotnullable (Opus 5.5): Docs: stale pass, x64-first, mod rule, zero-pixel goal
  - `3107018` isnotnullable (Opus 5.5): Docs: PR #98 in the history and changelog

- **`3c7f48d`** · 2026-12-17 · isnotnullable (Opus 5.5) · 64-bit release
  [r496](https://github.com/isnotnullable/quake2-modern/releases/tag/r496),
  the first 64-bit Windows release (with bridge32), published by
  `release.yml`; docs name it.
  - `3c7f48d` isnotnullable (Opus 5.5): Docs: r496, the first 64-bit release

- **`fbd50e7`** · 2026-12-17 · isnotnullable (Opus 5.5) · merge of PR #96
  The Windows release is the 64-bit build with bridge32, as the owner
  decided (Q2 Modern is 64-bit; bridge32 loads the old 32-bit mods):
  `release.yml` builds it with MinGW and publishes
  `quake2-modern-windows-x64.zip`, which the invite page, the site and the
  Discord bot now link to. The 32-bit build stays in CI. Docs no longer call
  the 64-bit build experimental.
  - `a8bea86` isnotnullable (Opus 5.5): Windows release: the 64-bit build with bridge32

- **`1bf05b2`** · 2026-12-17 · isnotnullable (Opus 5.5) · merge of PR #95
  Real 32-bit mods through bridge32: Gloom 1.5a, built from its source,
  runs bridged on gloom1a and gloom2; the original AQ2:TNG 2.81 DLL stops
  at startup for want of Winsock in bridge32. `gamebench`'s scripted player
  carries an `ip` key, which Gloom needs. Where each mod can be downloaded
  from automatically.
  - `80cb077` isnotnullable (Opus 5.5): gamebench: an ip key for the scripted player; real mods through bridge32
  - `7633021` isnotnullable (Opus 5.5): Docs: changelog hash for the real-mods change

- **`9cef513`** · 2026-12-17 · isnotnullable (Opus 5.5) · first release
  The first release, [r490](https://github.com/isnotnullable/quake2-modern/releases/tag/r490)
  (32-bit Windows, engine only), published by `release.yml` with the owner's
  go-ahead; later zips leave out the linker's `.lib` and `.exp` files.
  - `9cef513` isnotnullable (Opus 5.5): First release r490; release zip without .lib/.exp

- **`830dc53`** · 2026-12-16 23:11 · isnotnullable (Opus 5.5) · merge of PR #91
  Invite links and the friend download: `invite`, the `q2modern://` link
  (`cl_links`), the invite page (`site/`, `pages.yml`), the Windows release
  (`release.yml`), game data found on first run (`gamedata`),
  `cl_discord 3` ("Join game" and "Get Q2 Modern" buttons), and the Discord
  bot (`tools/discord-bot`, Cloudflare Workers); tests against the mock. Also fixes the macOS build, red since the CTF game went in: id's
  `stricmp` calls in `ctf/` use `Q_stricmp`, and `CTFDrop_Flag` is void like
  every item's drop.
  - `b116fe5` isnotnullable (Opus 5.5): Invite links, the friend download and finding the game data
  - `bf78d7f` isnotnullable (Opus 5.5): Merge main (PR #92); CTF game builds on macOS again (`Q_stricmp`, flag drop returns void)
  - `e72e32f` isnotnullable (Opus 5.5): Discord bot for invite links (Cloudflare Workers)

- **`f60b29a`** · 2026-12-16 · isnotnullable (Opus 5.5) · merge of PR #92
  64-bit build: bridge32 fetched at its PR #43 (`045b675`), the candidate
  for its 1.0, instead of PR #17 (`7fdeee9`); bridged game code 27% to 42%
  faster in a cloud container, every frame the same as native on base1,
  base2 and jail1.
  - `8341517` isnotnullable (Opus 5.5): 64-bit build: bridge32 at its 1.0 candidate
  - `9b1488d` isnotnullable (Opus 5.5): Docs: changelog hash for the bridge32 update

- **`3741958`** · 2026-12-16 22:46 · isnotnullable (Opus 5.5) · merge of PR #82
  Discord: the project's registered application, "q2-modern"
  (`1582584593607819356`), is `cl_discord_appid`'s default, so
  `cl_discord 1` or 2 is all a player sets; the id is no longer saved to
  `config.cfg`, so a changed default always applies.
  - `49c7f4b` isnotnullable (Opus 5.5): Discord: the project's application id as the default
  - `2ab3aa7` isnotnullable (Opus 5.5): Docs: Discord default id is PR #82
  - `895b7a6` isnotnullable (Opus 5.5): Merge main (PRs #81 to #90) into the Discord default-id branch

- **`e846d9a`** · 2026-12-16 · isnotnullable (Opus 5.5) · merge of PR #90
  Renderer test suite: the five long demos again on the GTX 1080 Ti (PR #85's
  Vulkan fix: every frame drawn; software 0.66 to 1.26 against OpenGL),
  software pixel-identical between Windows and Linux with PRs #86 and #89,
  and the note that frame hashes need the same `baseq2/players` on both.
  - `bb3df3f` isnotnullable (Opus 5.5): Renderer test suite: long-demo rerun (Vulkan every frame), software identical on Windows and Linux
  - `f8089ef` isnotnullable (Opus 5.5): Changelog: PR #90

- **`00883b9`** · 2026-12-16 18:13 · isnotnullable (Opus 5.5) · merge of PR #89
  Software crash on Windows fixed (stress32 frame 2333, q2dm3_thresh_immortal
  frame 37644): PR #79's perspective model drawer clamps the skin position
  before converting it; past 2^31 the conversion gave a pointer below the skin.
  - `11cd5a8` isnotnullable (Opus 5.5): ref_soft: clamp the perspective model skin position before converting it (Windows crash)
  - `756429b` isnotnullable (Opus 5.5): Docs and changelog: PR #89
  - `4406046` isnotnullable (Opus 5.5): Changelog: PR #89 ready to merge

- **`2b328e5`** · 2026-12-16 · isnotnullable (Opus 5.5) · merge of PR #88
  Docs reorganised to tell the project's story: README as the front page
  (the goal, where it stands, what's left, how to get it, every doc and what
  it's for, how the project is made); in this file the four parts, status and
  plan at a glance, Done grouped by area, open pull requests brought up to
  date, the History rows PRs #71, #73, #81, #85 and #87 were missing; project
  activity with the owner giving feedback against AI left alone
  (`scripts/activity_modes.py`, `docs/activity/`). Nothing about what changed
  when was removed.
  - `3a39c8f` isnotnullable (Opus 5.5): Docs: tell the project's story; project activity with the owner and alone
  - `a905906` isnotnullable (Opus 5.5): Known limitations: the 64-bit build still fetches bridge32 at its PR #17

- **`34093fb`** · 2026-12-16 17:02 · isnotnullable (Opus 5.5) · merge of PR #87
  Docs: Renderer fixes, one list of every fix to how a renderer draws (found
  with the renderer test suite), with demo1's numbers before and after.
  - `8cb9739` isnotnullable (Opus 5.5): Docs: Renderer fixes, one list of every fix to how a renderer draws
  - `4163787` isnotnullable (Opus 5.5): Changelog: PR #87

- **`bdb0ea4`** · 2026-12-16 12:39 · isnotnullable (Opus 5.5) · merge of PR #73
  Upscalers: settings window and previews; cinematics look options.
  `tools/upscale-common`: an options window built from each tool's option
  list (tabs, remembered choices, compare one option across its values) and a
  preview page (every previewed setting side by side, zoom, nearest/smooth,
  before/after slider, the full-run command per setting), for both upscalers.
  `upscale.ps1 -Gui`, `-Preview`/`-Sweep`, `-Model` (animevideov3, x4plus,
  x4plus-anime, lanczos), `-Denoise`, `-Interp` (RIFE model or none),
  `-Deband` (now on by default), `-Sharpen` (unsharp mask, 0.25 by default), `-Grain`; videos
  are re-made when their settings change; `upscale.sh` gets `DEBAND`,
  `SHARPEN`, `GRAIN`. Defaults chosen from previews on the owner's PC.
  - `eba4efc` isnotnullable (Opus 5.5): Upscale tools: options window and preview page; cinematics look options
  - `aff86a3` isnotnullable (Opus 5.5): Merge main (PR #71) into the upscale options branch
  - `518236f` isnotnullable (Opus 5.5): Docs: upscaler settings window and previews; changelog hashes for PR #71
  - `04a64b2` isnotnullable (Opus 5.5): Docs: PR #73 in open pull requests
  - `25b59cd` isnotnullable (Opus 5.5): Options window: rows packed at the top, each option's explanation shown under it
  - `15366e0` isnotnullable (Opus 5.5): Options window: no needless scrollbar; explanations for Stretch and sample frames
  - `b1b174b` isnotnullable (Opus 5.5): Preview page: 1x by default (upscaled pictures pixel for pixel, the original stretched to match), larger tiles, zoomed views start on the centre
  - `38dd6a9` isnotnullable (Opus 5.5): Upscaler previews from the PC: wider comparison steps, deband on by default, unsharp sharpening; clip preview and page-open fixes
  - `a4c046e` isnotnullable (Opus 5.5): Upscaler: sharpen 0.25 by default (offsets deband's softening); preview page tells apart sets that share a label
  - `10636b7` isnotnullable (Opus 5.5): Merge main (PRs #64 to #86) into the upscale options branch

- **`aad1533`** · 2026-12-16 12:27 · isnotnullable (Opus 5.5) · merge of PR #86
  Same software frames on every platform: sin, cos, tan and the arc
  functions from q_shared.c instead of the C library, no fused
  multiply-adds, and the scene's entities drawn in the order they were added
  instead of sorted by pointer.
  - `bcd8225` isnotnullable (Opus 5.5): Same software frames on every platform: own trig maths, no FMA, entities in a fixed order
  - `744d3af` isnotnullable (Opus 5.5): Docs and changelog: PR #86
  - `37107b6` isnotnullable (Opus 5.5): Changelog: PR #86 ready to merge

- **`53d11b5`** · 2026-12-16 · isnotnullable (Opus 5.5)
  Changelog: PR #85 merge hash filled in.
- **`9314e93`** · 2026-12-16 12:21 · isnotnullable (Opus 5.5) · merge of PR #85
  Vulkan: reading frames back no longer allocates a command buffer each
  time, so long renderer test captures don't run out of memory near 95,000
  frames.
  - `de88e74` isnotnullable (Opus 5.5): Vulkan: reuse the one-shot command buffer
- **`5d7b97d`** · 2026-12-16 · isnotnullable (Opus 5.5) · merge of PR #84
  Renderer test suite: the first full run (20 demos, software, OpenGL and
  Vulkan on the owner's GTX 1080 Ti): report, overview and per-demo charts in
  `tools/rendertest/results/2026-12-16-gtx1080ti`; changelog hashes for PRs
  #66 and #83.
  - `7a2ec78` isnotnullable (Opus 5.5): Renderer test suite: first full run on the GTX 1080 Ti
  - `56ee57e` isnotnullable (Opus 5.5): Docs: PR #84 number

- **`0ca1b29`** · 2026-12-16 02:49 · isnotnullable (Opus 5.5) · merge of PR #83
  16:9 console background: each side is the original's row shading plus
  patches of its grain from random places, instead of a mirror image.
  - `b14cb32` isnotnullable (Opus 5.5): 16:9 console: quilt the sides from the original's grain instead of mirroring
  - `7080dce` isnotnullable (Opus 5.5): Docs: quilted console sides
  - `0045a15` isnotnullable (Opus 5.5): Changelog: PR #83
  - `9d4a6d9` isnotnullable (Opus 5.5): Changelog: PR #83 ready to merge

- **`876f94c`** · 2026-12-16 02:34 · isnotnullable (Opus 5.5) · merge of PR #81
  Builds pin real-world behaviour instead of "undefined behaviour":
  `-fwrapv`, `-fwrapv-pointer`, `-fno-strict-aliasing`,
  `-fno-delete-null-pointer-checks`, `-fno-finite-loops` on GCC/Clang,
  bridge32 included (MSVC has no working switch for signed overflow);
  demo1 fps unchanged, frames pixel-identical.
  - `1e7198b` isnotnullable (Opus 5.5): Builds pin real-world behaviour instead of "undefined behaviour"
  - `0087be7` isnotnullable (Opus 5.5): MSVC: signed-overflow switch only if the compiler takes it
  - `4525aa8` isnotnullable (Opus 5.5): Changelog: PR #81 ready to merge

- **`11129a3`** · 2026-12-16 02:17 · isnotnullable (Opus 5.5) · merge of PR #80
  Texture tool: the game-texture models run in `q2onnx`, a C program that
  loads ONNX Runtime with DirectML when it runs; no Python needed.
  - `ac639c0` isnotnullable (Opus 5.5): Upscale textures: run the game-texture models in C (q2onnx), no Python
  - `b44a0d3` isnotnullable (Opus 5.5): Docs: q2onnx runs the game-texture models without Python
  - `afc8c0d` isnotnullable (Opus 5.5): Changelog: PR #80
  - `f561f5d` isnotnullable (Opus 5.5): Changelog: PR #80 ready to merge

- **`0da20c6`** · 2026-12-16 00:19 · isnotnullable (Opus 5.5) · merge of PR #75
  AI texture tool: an options window (model, 2x/4x, sharpen, grain,
  lettering, contrast check, console background size) with previews against
  the originals; the console background at the desktop's height by default;
  colour the AI washes out put back; optional game-texture models, one per
  kind of art (world, weapons, characters, items, menu art).
  - `5736937` isnotnullable (Opus 5.5): Upscale textures: options window and previews; model, scale, sharpen, console size
  - `24a7a84` isnotnullable (Opus 5.5): Changelog: PR #75
  - `5dce822` isnotnullable (Opus 5.5): AI textures: restore the colour speckles the AI washes out
  - `fd75ade` isnotnullable (Opus 5.5): Upscale textures: game-texture ONNX models; a model per kind of art
  - `881a84e` isnotnullable (Opus 5.5): Upscale textures preview: short set folders; skip sets that can't run
  - `c882959` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7
  - `866f4c4` isnotnullable (Opus 5.5): Changelog: PR #75 ready to merge

- **`1366863`** · 2026-12-16 00:04 · isnotnullable (Opus 5.5) · merge of PR #79
  Pixel-identical renderers, step 5: models drawn as OpenGL draws them
  (perspective-correct skin and light, OpenGL's power-of-two skin, its roll
  direction); demo1 against OpenGL 1.79 -> 0.73 of 255, visibly different
  pixels 3.52% -> 0.83%.
  - `f107409` isnotnullable (Opus 5.5): ref_soft: true-colour models drawn as OpenGL draws them (sw_lightcurve 1)
  - `fad7548` isnotnullable (Opus 5.5): Docs and changelog: PR #79
  - `6d9c291` isnotnullable (Opus 5.5): Changelog: PR #79 ready to merge

- **`1ec9b12`** · 2026-12-15 · isnotnullable (Opus 5.5) · merge of PR #78
  Pixel-identical renderers, step 4: wall light sampled at texel centres
  as OpenGL's lightmap is; demo1 world only 0.64 -> 0.55 of 255.
  - `d511168` isnotnullable (Opus 5.5): ref_soft: wall light sampled at texel centres, as OpenGL's lightmap
  - `1f1aafa` isnotnullable (Opus 5.5): Changelog: PR #78
  - `e7d347b` isnotnullable (Opus 5.5): Changelog: PR #78 ready to merge

- **`362c274`** · 2026-12-15 · isnotnullable (Opus 5.5) · merge of PR #77
  Pixel-identical renderers, step 3: true colour rounds to nearest in
  every filter, light and blend step; software against OpenGL on demo1
  2.61 -> 1.79 of 255.
  - `e54db95` isnotnullable (Opus 5.5): ref_soft: true colour rounds to nearest, as GPUs filter and blend
  - `c7cb88c` isnotnullable (Opus 5.5): Changelog: PR #77
  - `e567d7d` isnotnullable (Opus 5.5): Changelog: PR #77 ready to merge

- **`4d53cbc`** · 2026-12-15 · isnotnullable (Opus 5.5) · merge of PR #76
  Fix: the macOS universal build's arm64 half failed in the software
  renderer (`r_simd_sse41` was declared only for x86, since PR #57).
  - `59621e2` isnotnullable (Opus 5.5): ref_soft: r_simd_sse41 declared outside the x86 block (macOS arm64 build)
  - `dd3c3f3` isnotnullable (Opus 5.5): Changelog: PR #76
  - `9f315bf` isnotnullable (Opus 5.5): Changelog: PR #76 ready to merge

- **`c218b5a`** · 2026-12-15 22:37 · isnotnullable (Opus 5.5) · merge of PR #66
  Renderer test suite (`tools/rendertest`): `capture` plays a demo at a
  fixed 100 frames of game time a second with seeded effects and reads
  every frame back; `rtcompare` compares the renderers frame by frame as
  they play; 20 demos. Software renderer: models cut by the right screen
  edge no longer race between render threads. Command-line commands are no
  longer cut at a `+` or `-` inside an argument.
  - `923a6db` isnotnullable (Opus 5.5): Software renderer: models at the right screen edge drawn by the band that owns their rows
  - `2df0182` isnotnullable (Opus 5.5): Merge main into claude/project-thread-nc7d8s
  - `d245044` isnotnullable (Opus 5.5): Renderer test suite: frame-exact capture and frame-by-frame comparison
  - `931e39d` isnotnullable (Opus 5.5): Docs: PR #66 number, open pull requests
  - `349614b` isnotnullable (Opus 5.5): Vulkan readback for capture: one host-cached buffer, read in one copy; run-suite.ps1 under PowerShell 5.1
  - `b4bccfa` isnotnullable (Opus 5.5): Merge main (PRs #65 and #67) into claude/project-thread-nc7d8s
  - `fbd91f6` isnotnullable (Opus 5.5): capture: an error (missing demo or map) ends the capture and quits with capture_quit; docs
  - `fcab10d` isnotnullable (Opus 5.5): Merge main (PR #69); changelog: PR #66 ready to merge
  - `2952b49` isnotnullable (Opus 5.5): Merge main (PRs #48, #49, #70, #71, #72); changelog: PR #66 ready to merge
  - `51e27c7` isnotnullable (Opus 5.5): Merge main (PR #68) into claude/project-thread-nc7d8s
  - `f7f8773` isnotnullable (Opus 5.5): Merge main (PR #74) into claude/project-thread-nc7d8s
  - `ee1777b` isnotnullable (Opus 5.5): Merge main (PR #64) into claude/project-thread-nc7d8s

- **`4016b46`** · 2026-12-15 20:32 · isnotnullable (Opus 5.5) · merge of PR #64
  AI menu and console font: original glyphs with sharpened outlines, no AI,
  drawn filtered in OpenGL; OpenGL no longer loads images before its image
  system is set up (the Video menu banner came out solid white). Signs that
  are mostly lettering: original smoothly scaled, no AI.
  - `913c37a` isnotnullable (Opus 5.5): AI menu font with sharp outlines; no image loads before GL_InitImages
  - `d1a0a33` isnotnullable (Opus 5.5): Changelog: PR #64
  - `6942839` isnotnullable (Opus 5.5): AI signs that are mostly lettering: original, no AI
  - `fe56cf4` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7
  - `1a29018` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7
  - `5ac9fa8` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7

- **`c600f8f`** · 2026-12-15 20:31 · isnotnullable (Opus 5.5) · merge of PR #74
  Pixel-identical renderers, step 2: true-colour models lit as OpenGL
  lights them; software against OpenGL on demo1 3.04 -> 2.61 of 255.
  - `0f35425` isnotnullable (Opus 5.5): ref_soft: true-colour models lit as OpenGL lights them (sw_lightcurve 1)
  - `d4f7766` isnotnullable (Opus 5.5): Docs: models lit as OpenGL
  - `e74f7b0` isnotnullable (Opus 5.5): Changelog: PR #74 ready to merge
  - `c44da1c` isnotnullable (Opus 5.5): Merge main (PR #68) into soft-gl-models

- **`9e9a545`** · 2026-12-15 20:29 · isnotnullable (Opus 5.5) · merge of PR #68
  Hosting without port forwarding: a game for more than one player asks the
  router to forward its UDP port (UPnP IGD, then NAT-PMP), renews the lease
  and removes it on shutdown, and says in plain words where others can join
  or what to do when the router can't help (UPnP off, refused, port taken,
  CGNAT). `net_upnp` and an "open router port" start-server option;
  `portmap` command; tests against a mock router in `tools/portmap-test`.
  Tested on the owner's Xfinity gateway with UPnP off: reported correctly.
  - `3102042` isnotnullable (Opus 5.5): Hosting: open the server port on the router (UPnP / NAT-PMP)
  - `3e3bbb4` isnotnullable (Opus 5.5): Merge main (PR #67) into the hosting branch
  - `bae3d26` isnotnullable (Opus 5.5): Docs: PR #67 off the open pull requests list
  - `b49bf03` isnotnullable (Opus 5.5): portmap-test: real-router check script for Windows; changelog hashes
  - `475f737` isnotnullable (Opus 5.5): portmap-test: router-test.ps1 runs the server without redirected stdin
  - `2f0e291` isnotnullable (Opus 5.5): Merge main (PRs #65, #69) into the hosting branch; PR #68 ready to merge
  - `3f38608` isnotnullable (Opus 5.5): Merge main (PRs #49, #70) into the hosting branch; router port row kept on the new start-server page
  - `38a8ee2` isnotnullable (Opus 5.5): Merge main (PRs #48, #71, #72) into the hosting branch

- **`b3ef7a7`** · 2026-12-15 20:24 · isnotnullable (Opus 5.5) · merge of PR #71
  upscale-cinematics: any output size, desktop resolution by default.
  `upscale.ps1 -Resolution desktop|WxH [-Stretch]` (Linux `RES`, `STRETCH`):
  Real-ESRGAN still upscales 4x, then ffmpeg scales with Lanczos to the target,
  4:3 fitted inside it unless stretched. A video made at another size is
  re-encoded from the kept frames instead of being skipped.
  - `e0e7121` isnotnullable (Opus 5.5): upscale-cinematics: any output size, desktop resolution by default
  - `4d68658` isnotnullable (Opus 5.5): Merge main (PRs #49, #70) into the cinematics resolution branch
  - `1009d55` isnotnullable (Opus 5.5): Merge main (PR #72) into the cinematics resolution branch
  - `20d64cb` isnotnullable (Opus 5.5): Merge main (PR #48) into the cinematics resolution branch

- **`db3ddbb`** · 2026-12-15 20:20 · isnotnullable (Opus 5.5) · merge of PR #48
  Discord integration as the GPL-safe stand-in for Steam friends: the plan
  (Discord's Social SDK and Game SDK are proprietary, so the engine speaks
  Discord's local IPC protocol itself), then Rich Presence, Join and Ask to
  Join behind `cl_discord`, off by default, with a mock of the Discord app
  and 65 checks run in CI. Not yet checked against the real Discord app.
  - `4484747` isnotnullable (Opus 5.5): Plan: Discord integration instead of Steam friends
  - `9d72b73` isnotnullable (Opus 5.5): Discord: Rich Presence, Join and Ask to Join over local IPC
  - `8b4b3bf` isnotnullable (Opus 5.5): Merge main into the Discord branch; Docs: PR #48 merged
  - `9d00f94` isnotnullable (Opus 5.5): Merge main (PR #49) into the Discord branch; Discord in the Modern preset and Options > interface

- **`b6c7d16`** · 2026-12-15 20:19 · isnotnullable (Opus 5.5) · merge of PR #72
  Pixel-identical renderers, step 1: the software renderer's true-colour
  walls are lit with OpenGL's maths (`sw_lightcurve 1`); software against
  OpenGL on demo1 goes from 7.03 to 3.04 of 255.
  - `585d0aa` isnotnullable (Opus 5.5): ref_soft: true-colour walls lit as OpenGL lights them (sw_lightcurve 1)
  - `d71f6bf` isnotnullable (Opus 5.5): Docs: sw_lightcurve
  - `909daa6` isnotnullable (Opus 5.5): Merge main (PR #49) into soft-gl-light

- **`e60fc72`** · 2026-12-15 20:16 · isnotnullable (Opus 5.5) · merge of PR #49
  Full settings menus: Options is now a hub with the Pure Q2 / Modern
  preset (and the game code choice once the Modern game is installed) and
  pages for sound, controls, video, cinematics and the interface. The video
  menu is one page for all three renderers with vsync, frame rate limit,
  water reflections and the three software texture looks; id's 3Dfx and
  PowerVR entries are gone. `preset pure|modern` in the console. Fixes a
  stale pointer when a latched cvar (`game`) was set twice. The Modern game
  (`modern/`, id's game code plus extras under `Q2_MODERN`) with the
  objective compass, pointing at the nearest exit to an unvisited level.
  Per-player railgun trail colours, relayed by the engine's server only to
  clients that announce `cl_extensions`. Subtitles for spoken sounds and
  cinematics, made locally by `tools/subtitles`. The mod installer: a
  Mods page and console commands that download a mod in the background over
  HTTPS, check its SHA-256 and unpack it into its own game folder; the list
  of ten mods is in, their links and checksums are not yet. id's Capture
  the Flag game code is built into `ctf/`. The menu's turning logo turns
  smoothly in Modern (`m_smoothspin`). From the first PC test: Vulkan gets
  "sync every frame", video texture changes apply at once in every
  renderer, the cinematics page can play any cinematic, and the start
  server page finds every map (id's deathmatch maps were missing) and
  sorts them into kinds.
  - `6993c93` isnotnullable (Opus 5.5): Settings menus: Pure Q2 / Modern preset, options pages, one video page
  - `dcca1a3` isnotnullable (Opus 5.5): Changelog: PR #49 commit hash
  - `c2298a9` isnotnullable (Opus 5.5): Modern game library and the objective compass
  - `b8b522e` isnotnullable (Opus 5.5): Per-player railgun trail colours
  - `e394880` isnotnullable (Opus 5.5): Subtitles and tools/subtitles
  - `63b983d` isnotnullable (Opus 5.5): Plan: mod installer design
  - `ba00d1c` isnotnullable (Opus 5.5): Mod installer: downloads, checksums, zip unpacking, Mods page
  - `939724a` isnotnullable (Opus 5.5): Changelog: mod installer commit hash
  - `b6658a7` isnotnullable (Opus 5.5): Capture the Flag built with the game; mods with built-in code and a data file
  - `7bc1864` isnotnullable (Opus 5.5): Changelog: Capture the Flag commit hash
  - `61a8ded` isnotnullable (Opus 5.5): hash_mod.py checks the mirror is the same file and can add the block to the list
  - `3e852b1` isnotnullable (Opus 5.5): Mod list: Chaos Deathmatch in place of Paintball 2
  - `eec9aa1` isnotnullable (Opus 5.5): Smooth turning menu logo (m_smoothspin, Modern)
  - `52fbf61` isnotnullable (Opus 5.5): Merge main (PRs #47, #50 to #59) into the settings menus branch
  - `a3386a7` isnotnullable (Opus 5.5): Video page: sync every frame in Vulkan, texture changes apply at once; watch a cinematic
  - `3c8e4c2` isnotnullable (Opus 5.5): Video page, software: reflections and AI world graphics switch to true colour
  - `74c4056` isnotnullable (Opus 5.5): Start server page: every map found, sorted into kinds, plainer names
  - `d575845` isnotnullable (Opus 5.5): Video page: don't look up the banner during renderer init (white banner in OpenGL)
  - `a66a9f7` isnotnullable (Opus 5.5): Video page, software: AI menu and HUD art row
  - `b97debb` isnotnullable (Opus 5.5): Merge main (PRs #60 to #63, #67) into the settings menus branch
  - `9bfc277` isnotnullable (Opus 5.5): Merge main (PRs #65, #69, #70); docs ready to merge (README, docs/DETAILS.md, status)

- **`92616b7`** · 2026-12-15 20:12 · isnotnullable (Opus 5.5) · merge of PR #70
  Known limitations: the 64-bit Windows build has run on real hardware
  (bridged mods matched native frame for frame); the bridged-mod limits are
  stated exactly.
  - `ef55e11` isnotnullable (Opus 5.5): Docs: known limitations for the 64-bit build and bridged mods
  - `014fb1d` isnotnullable (Opus 5.5): Changelog: PR #70

- **`c5e22b8`** · 2026-12-15 19:58 · isnotnullable (Opus 5.5) · merge of PR #69
  Documentation pass: the README is a short overview (what it is, highlights,
  how to get and play it), the specifics move to a new detailed guide,
  `docs/DETAILS.md`; stale text fixed (open pull requests, settings menus
  status, the software renderer's AI menu art in the texture tool's README,
  changelog hashes for PRs #65 and #67).
  - `ffdf0e8` isnotnullable (Opus 5.5): Docs: short README, detailed guide in docs/DETAILS.md; stale pass

- **`ebdfa8b`** · 2026-12-15 18:13 · isnotnullable (Opus 5.5) · merge of PR #65
  32-bit `gamex86.dll` mods in a 64-bit engine through bridge32; `gamebench`;
  dedicated servers run the command line after `+map` and start without a
  console on stdin; clip brushes no longer hand the game a surface read from
  before `map_surfaces`; experimental 64-bit Windows build in CI.
  - `d668abe` isnotnullable (Opus 5.5): bridge32: run 32-bit gamex86.dll mods in a 64-bit engine; gamebench
  - `0cb8d30` isnotnullable (Opus 5.5): Changelog: PR #65
  - `23ff91d` isnotnullable (Opus 5.5): Dedicated server on Windows: no console input when stdin isn't a console
  - `63b4979` isnotnullable (Opus 5.5): bridge32: share the engine's rand(); gamebench edict dumps
  - `be29bc0` isnotnullable (Opus 5.5): Clip brushes trace as nullsurface instead of map_surfaces[-1]
  - `0f7dd24` isnotnullable (Opus 5.5): Merge main into claude/project-thread-crenbz; bridge32 results
  - `e46ae39` isnotnullable (Opus 5.5): Docs: bridge32 matches native on all three maps on the 2990WX

- **`163d445`** · 2026-12-15 17:58 · isnotnullable (Opus 5.5) · merge of PR #67
  Software renderer: AI-upscaled menu, HUD and console art (`r_upscaled_pics`)
  in true colour, shrunk files area-averaged so thin font strokes stay whole.
  - `a36d486` isnotnullable (Opus 5.5): ref_soft: AI-upscaled menu, HUD and console pics in true colour
  - `06cbbb1` isnotnullable (Opus 5.5): Docs: software AI menu and HUD art
  - `db59aaa` isnotnullable (Opus 5.5): Changelog: PR #67 ready to merge

- **`c8a8a1b`** · 2026-12-15 · isnotnullable (Opus 5.5) · merge of PR #63
  Software renderer thread scaling on the 2990WX (8c8t to 32c64t; 8-bit,
  true colour, true colour + AI textures) replaces the first chart of the
  performance section. For it: a 64-bit Windows build works (id's pointer
  casts to long cut addresses above 4 GB; the profiler builds), and
  `sw_threads N` goes up to 64 (the default still stops at 32).
  - `2fdf9bf` isnotnullable (Opus 5.5): ref_soft: sw_threads N up to 64 (default unchanged)
  - `2e9767a` isnotnullable (Opus 5.5): ref_soft: profiler builds for 64-bit Windows
  - `4f02214` isnotnullable (Opus 5.5): ref_soft: 64-bit Windows fixes (pointers cast to long)
  - `35959ce` isnotnullable (Opus 5.5): Docs: software thread-scaling chart
  - `f6b1add` isnotnullable (Opus 5.5): Docs: thread_sweep.py in the benchmark README

- **`6ea2d80`** · 2026-12-15 17:10 · isnotnullable (Opus 5.5) · merge of PR #62
  AI walls and skins with lettering (signs, panels, crates, rocket and bomb
  markings) take their letters from the smoothly scaled original, no grain.
  - `e78b45c` isnotnullable (Opus 5.5): AI textures: text-safe walls and skins with lettering
  - `23e8f0c` isnotnullable (Opus 5.5): Changelog: PR #62

- **`b404133`** · 2026-12-15 17:04 · isnotnullable (Opus 5.5) · merge of PR #61
  AI menu and HUD art: lettering drawn smooth (Lanczos) instead of Scale4x;
  software renderer: model skins at the upscaled files' 4x.
  - `95798a4` isnotnullable (Opus 5.5): AI menu and HUD art: smooth lettering instead of Scale4x
  - `3f30c11` isnotnullable (Opus 5.5): Software upscaled: model skins at the files' own 4x
  - `04ad280` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7
  - `ebc2050` isnotnullable (Opus 5.5): Changelog: PR #61

- **`75057ef`** · 2026-12-15 16:48 · isnotnullable (Opus 5.5)
  Docs: changelog fixes: a stray duplicate sub-commit line under PR #60
  removed.
- **`f53bb7c`** · 2026-12-15 16:48 · isnotnullable (Opus 5.5)
  Docs: the activity chart is a clean single-day view, cut at the end of the
  owner's day (2026-12-15 05:00 UTC), before the next day's commits.
- **`ef0ec9f`** · 2026-12-15 16:45 · isnotnullable (Opus 5.5)
  Docs: the activity chart is a fixed snapshot ending at the last overnight
  commit (2026-12-15 06:03 UTC), no longer redrawn with new commits; empty
  hours after it dropped.
- **`e600674`** · 2026-12-15 16:11 · isnotnullable (Opus 5.5) · merge of PR #60
  Benchmark charts that can't be misread: the per-frame charts draw every
  renderer, OpenGL included, on one fixed scale (fps / 100, so 1.09 = 109
  fps), so noise in OpenGL's fps no longer moves the other lines. Each
  title names its demo, build and date; a caption above each chart gives
  the numbers; newest build first; the table gains a Vulkan / OpenGL
  column, with a note on OpenGL's run-to-run spread on the 2990WX.
  - `f33a880` isnotnullable (Opus 5.5): Benchmark charts: clear titles, captions and order
  - `b2e54db` isnotnullable (Opus 5.5): Benchmark charts: every renderer on a fixed 100-fps scale

- **`2e5c63a`** · 2026-12-15 14:40 · isnotnullable (Opus 5.5) · merge of PR #59
  Docs: AI-upscaled texture examples, five original-against-AI screenshot
  pairs with 1:1 details (screenshots only, no textures).
  - `5347305` isnotnullable (Opus 5.5): Docs: AI-upscaled texture examples (screenshots)
  - `68c58b8` isnotnullable (Opus 5.5): Changelog: PR #59

- **`66d2261`** · 2026-12-15 14:36 · isnotnullable (Opus 5.5) · merge of PR #58
  Software renderer: AI-upscaled walls (nearest mip) and model skins at 2x
  in true colour, loaded with the map; pixel-identical with the option off.
  - `3a3f386` isnotnullable (Opus 5.5): Software renderer: AI-upscaled walls and skins at 2x in true colour
  - `23715f3` isnotnullable (Opus 5.5): Software upscaled: fix animated textures, keep the off path as fast as before
  - `5ded51b` isnotnullable (Opus 5.5): Software upscaled: load the textures with the map, not on first sight
  - `219b8fd` isnotnullable (Opus 5.5): Software upscaled: keep the SIMD paths to 1x planes and skins
  - `b1bbe18` isnotnullable (Opus 5.5): Changelog: PR #58

- **`8532e6c`** · 2026-12-15 14:26 · isnotnullable (Opus 5.5) · merge of PR #47
  16:9 console background: the sides are now the original's outer band
  mirrored, with no seam (the AI-painted sides stayed streaky after colour
  and grain matching; `--ai-sides` keeps them, matched to the original's
  colour, seam brightness and grain, without the stripe in their outer rows).
  - `e2f652a` isnotnullable (Opus 5.5): 16:9 console: match the painted sides to the original
  - `547c7c6` isnotnullable (Opus 5.5): Changelog: PR #47
  - `4005454` isnotnullable (Opus 5.5): 16:9 console: gentler colour match (block stats, gain 0.67–1.5)
  - `852b167` isnotnullable (Opus 5.5): 16:9 console: mirror the original's outer band for the sides
  - `6156d33` isnotnullable (Opus 5.5): q2texprep: describe the mirrored sides in its usage text
  - `9b48727` isnotnullable (Opus 5.5): 16:9 console: reflect over the outer 3 columns too (no line at the axis)
  - `7f5a901` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7
  - `3e2d2e4` isnotnullable (Opus 5.5): Merge main into claude/project-thread-9x8me7 (PRs #52-#57)

- **`eb69348`** · 2026-12-15 14:24 · isnotnullable (Opus 5.5)
  Docs: the activity chart shades the night of Dec 15 (03:04 to 13:55 UTC)
  as "Owner asleep", with a note on what landed overnight; the chart now
  extends to the end of a shaded period.

- **`85a461a`** · 2026-12-15 06:03 · isnotnullable (Opus 5.5) · merge of PR #57
  Software renderer: SSE4.1 surface-cache fill and model skins, used
  where the start-up timing picks SSE2 (Zen 1, Zen+, Bulldozer); the same
  pixels as C. About 11% on the 2990WX.
  - `10409a3` isnotnullable (Opus 5.5): ref_soft: SSE4.1 surface-cache fill and model skins
  - `63c2d79` isnotnullable (Opus 5.5): ref_soft: console names the SSE4.1 level
  - `86bb6aa` isnotnullable (Opus 5.5): Docs: PR #57; PR #56 merged
  - `15393ce` isnotnullable (Opus 5.5): Docs: PR #57 merged

- **`0d9dd1d`** · 2026-12-15 06:01 · isnotnullable (Opus 5.5) · merge of PR #56
  Software render threads' batch hand-off: the main thread spins for a
  batch to finish, wakes only sleeping threads, each on its own semaphore,
  and the shared counters have cache lines of their own. Stress demo 83.8
  to 94.6 fps on the 2990WX. Worker spinning (`sw_threadspin`) is there
  but off: no faster on that PC. Pixels unchanged. The benchmark JSON
  records sw_simd, sw_threadspin and sw_threadaffinity.
  - `c27ae5d` isnotnullable (Opus 5.5): ref_soft: render threads spin between job batches (sw_threadspin)
  - `abe92f2` isnotnullable (Opus 5.5): Docs: sw_threadspin; PR #55 merged
  - `03757ce` isnotnullable (Opus 5.5): ref_soft: spin on plain loads, counters on their own cache lines
  - `51891d1` isnotnullable (Opus 5.5): ref_soft: sw_threadspin off by default; 2990WX results

- **`f0a808f`** · 2026-12-15 05:24 · isnotnullable (Opus 5.5) · merge of PR #55
  2990WX benchmark results for build 5418ac2, with the 32-player stress
  demo: software 89.4 fps (demo1) and 83.8 (stress). OpenGL's run-to-run
  variance on that PC noted. The fps chart's rows lead with demo and build.
  - `3f6c1f0` isnotnullable (Opus 5.5): Benchmark: 2990WX results with the stress demo (build 5418ac2)
  - `966c375` isnotnullable (Opus 5.5): Docs: PR #55 merged

- **`2b298d0`** · 2026-12-15 04:23 · isnotnullable (Opus 5.5) · merge of PR #54
  Software renderer SIMD pass, part 2: the true-colour surface-cache fill
  and opaque model skins in AVX2, bit-identical to C. First 2990WX timings
  of the SIMD pass in the plan.
  - `13506e3` isnotnullable (Opus 5.5): ref_soft: AVX2 surface-cache fill
  - `cc28233` isnotnullable (Opus 5.5): Docs: PR #54 in the changelog
  - `455443a` isnotnullable (Opus 5.5): ref_soft: AVX2 model skins
  - `e349d68` isnotnullable (Opus 5.5): Docs: PR #54 merged; first 2990WX SIMD timings

- **`5418ac2`** · 2026-12-15 04:03 · isnotnullable (Opus 5.5) · merge of PR #53
  Software renderer SIMD pass, first part: the true-colour world span
  drawer in SSE2 and AVX2 and the frame compose in AVX2, bit-identical to
  C; `sw_simd` picks the fastest at start-up by timing each (or forces C,
  SSE2 or AVX2).
  - `fbcda4a` isnotnullable (Opus 5.5): ref_soft: SSE2 and AVX2 true-colour span drawer (sw_simd)
  - `a091829` isnotnullable (Opus 5.5): Docs: PR #53 in the changelog
  - `6ab3de7` isnotnullable (Opus 5.5): ref_soft: AVX2 frame compose
  - `a9dcab5` isnotnullable (Opus 5.5): Docs: PR #53 merged

- **`c2d68a4`** · 2026-12-15 03:37 · isnotnullable (Opus 5.5) · merge of PR #52
  Software renderer: every model triangle's setup (edge table, gradients,
  left-edge walk) runs on all render threads instead of the main thread,
  about 30% of the main thread's own work on the 32-player stress demo;
  pixel-identical output. Benchmark: `bench_shots` saves screenshots at
  chosen timedemo frames for image checks between builds.
  - `01da73c` isnotnullable (Opus 5.5): ref_soft: set up model triangles on every thread
  - `36b18df` isnotnullable (Opus 5.5): Docs: PR #52 in the changelog
  - `3ba1762` isnotnullable (Opus 5.5): Merge branch 'main' into soft-alias-setup-mt
  - `ea00d81` isnotnullable (Opus 5.5): Docs: PR #50 hash
  - `2f37d43` isnotnullable (Opus 5.5): Docs: PR #52 merged

- **`e828e04`** · 2026-12-15 03:21 · isnotnullable (Opus 5.5) · merge of PR #50
  Multiplayer demos, like the 32-player stress demo, play as timedemos:
  the client's anti-cheat check no longer resets `timedemo` to 0 during
  demo playback, so the benchmark gets a result for them.
  - `6725fd2` isnotnullable (Opus 5.5): Benchmark: multiplayer demos run as timedemos
  - `4a2d973` isnotnullable (Opus 5.5): Docs: PR #50 in the changelog
  - `fd3d9e3` isnotnullable (Opus 5.5): Merge main into bench-mp-demos; Docs: PR #50 merged

- **`0a41674`** · 2026-12-15 03:00 · isnotnullable (Opus 5.5) · merge of PR #51
  Docs: commits-per-hour chart of `main` (`scripts/commit_rate.py`, SVG and
  CSV in `docs/`), with shaded periods from `docs/commit-markers.json`;
  redrawn with each changelog update.
  - `5fe248a` isnotnullable (Opus 5.5): Docs: commits-per-hour chart
- **`1249a29`** · 2026-12-15 02:02 · isnotnullable (Opus 5.5) · merge of PR #46
  Build fix: the macOS (clang) build failed since PR #31 because
  `r_mirror.c` called three `r_main.c` functions without prototypes; they
  are now declared in `r_local.h`. Changelog: PR #45 hash and a missing
  PR #40 sub-commit.
  - `4670b85` isnotnullable (Opus 5.5): ref_soft: declare the r_main.c functions r_mirror.c calls
- **`1b8cc0c`** · 2026-12-15 01:58 · isnotnullable (Opus 5.5) · merge of PR #45
  Documentation stale pass and the first benchmark results: the 2990WX and
  GTX 1080 Ti on demo1 at 2560x1440 (software 73 fps, OpenGL 1,621,
  Vulkan 960), with the fps and per-frame charts. Takes in the docs audit
  of PR #39: Vulkan's first "faster than OpenGL" numbers marked as from
  before the PR #38 pacing fix, the history table brought up to PR #43,
  README lists the benchmark kit and test scenes.
  - `07c9976` isnotnullable (Opus 5.5): Docs: stale pass; first benchmark results
  - `36d9ac1` isnotnullable (Opus 5.5): Docs: PR #45 in the changelog
  - `f3cc96c` isnotnullable (Opus 5.5): Docs: take in the PR #39 audit
  - `abfe760` isnotnullable (Opus 5.5): Merge main into docs-stale-pass; Docs: PR #45 merged

- **`5488b6a`** · 2026-12-15 01:54 · isnotnullable (Opus 5.5) · merge of PR #44
  Docs: AI-upscaled textures are read by the Vulkan renderer too (it builds
  the OpenGL image code); the texture tool's README and this file said
  OpenGL only.
  - `b17cdfa` isnotnullable (Opus 5.5): Docs: AI-upscaled textures work in Vulkan too
  - `7358b4b` isnotnullable (Opus 5.5): Changelog: PR #44

- **`42b68d5`** · 2026-12-15 01:31 · isnotnullable (Opus 5.5) · merge of PR #43
  Benchmark results split each frame's time into the 3D view, presenting
  it, and (software) the part drawn by all render threads, so the serial
  part shows up on many-core machines.
  - `ab346d4` isnotnullable (Opus 5.5): Benchmark: where each frame's time goes
  - `0de4c6d` isnotnullable (Opus 5.5): Docs: per-frame time split (PR #43)
  - `ef6ca24` isnotnullable (Opus 5.5): Docs: PR #43 merged

- **`37a0a1f`** · 2026-12-15 01:27 · isnotnullable (Opus 5.5) · merge of PR #41
  Software renderer: the sky is drawn by every render thread, queued with
  the solid surfaces; it was the main thread's biggest job in outdoor
  scenes. Same pictures.
  - `ae5f415` isnotnullable (Opus 5.5): Software: draw the sky on every thread
  - `5f2082f` isnotnullable (Opus 5.5): Docs: the sky on every thread (PR #41)
  - `3a7315b` isnotnullable (Opus 5.5): Merge main into soft-sky-mt
  - `409be63` isnotnullable (Opus 5.5): Merge main into soft-sky-mt; docs: PR #41 merged

- **`1c1c9c2`** · 2026-12-15 01:24 · isnotnullable (Opus 5.5) · merge of PR #37
  AI textures keep their grit: fine grit, synthesised at the full
  resolution, is added to the plain parts of walls and skins (not to busy
  detail such as markings); model skins are padded along their UV islands so seams
  aren't darkened by the black gutter.
  - `af1c129` isnotnullable (Opus 5.5): AI textures: synthesised fine grain; skins padded along their UV islands
  - `67a1d16` isnotnullable (Opus 5.5): Changelog: PR #37
  - `b34ac21` isnotnullable (Opus 5.5): Grain: none on drawn lines or outside UV islands; pad skins with transparent gutters
  - `8578647` isnotnullable (Opus 5.5): Grain: twice as strong by default, and adjustable
  - `d7c3fae` isnotnullable (Opus 5.5): Grit on plain surfaces, none on busy detail
  - `cfad02d` isnotnullable (Opus 5.5): Merge main into the PR #37 branch; status
- **`9182967`** · 2026-12-15 01:17 · isnotnullable (Opus 5.5)
  Changelog: PR #32 and #35 merge hashes filled in.
- **`590b1b4`** · 2026-12-15 01:18 · isnotnullable (Opus 5.5) · merge of PR #35
  Vulkan particles are round discs at OpenGL's point size, instead of id's
  8x8 dot on a triangle, which looked like square blobs.
  - `df7177f` isnotnullable (Opus 5.5): Vulkan: round particles at OpenGL's point size
  - `4555696` isnotnullable (Opus 5.5): Merge main into vk-round-particles
  - `15a2744` isnotnullable (Opus 5.5): Merge main into vk-round-particles
- **`01abfbb`** · 2026-12-15 01:17 · isnotnullable (Opus 5.5) · merge of PR #32
  Water reflections (OpenGL and Vulkan): the water check looks below the
  middle of a surface instead of its first corner, which can sit inside
  the pool's bank and hide the reflection on some maps.
  - `849bcd8` isnotnullable (Opus 5.5): Water reflections: test for water below the middle of the surface
  - `e7d9da5` isnotnullable (Opus 5.5): Merge main into reflect-plane-centre
  - `9ab1c82` isnotnullable (Opus 5.5): Merge main into reflect-plane-centre
  - `bfb57a8` isnotnullable (Opus 5.5): Merge main into reflect-plane-centre
- **`f5ebead`** · 2026-12-15 01:13 · isnotnullable (Opus 5.5) · merge of PR #40
  Software renderer: translucent models (explosions, smoke) and translucent
  or large textured polygons (water, glass, close sprites) are drawn by
  every render thread in true colour, not just the main thread; same
  pictures. Found in the first profiling run.
  - `16b219f` isnotnullable (Opus 5.5): Software: draw translucent water and models on every thread
  - `ab87a63` isnotnullable (Opus 5.5): Docs: first profiling result (PR #40)
  - `8bb3f9d` isnotnullable (Opus 5.5): Docs: PR #40 merged

- **`16c62c1`** · 2026-12-15 01:02 · isnotnullable (Opus 5.5) · merge of PR #38
  Benchmark: `logical_cores` counts every CPU even from the 32-bit game,
  with `usable_cores` beside it; timedemos no longer hold each frame to a
  whole millisecond, which capped OpenGL and Vulkan near 1000 fps.
  - `52b6343` isnotnullable (Opus 5.5): Benchmark: all CPUs from a 32-bit build; timedemo frames under 1 ms
  - `407ad3f` isnotnullable (Opus 5.5): Docs: benchmark core counts and timedemo pacing (PR #38)
  - `6ad4103` isnotnullable (Opus 5.5): Docs: PR #38 merged

- **`1f691bc`** · 2026-12-15 00:57 · isnotnullable (Opus 5.5) · merge of PR #36
  Benchmark fixes from the first run on Windows: `bench_quit` no longer
  ends the run as the map starts (only an error quits); results record the
  window's pixel size and every logical CPU; demos run with `demomap`, so
  saves are left alone; the script names failed runs and exits with 1.
  - `c278527` isnotnullable (Opus 5.5): Benchmark: don't quit at map start; record pixel size
  - `47f704e` isnotnullable (Opus 5.5): Benchmark: count every CPU, keep saves, report failed runs
  - `b289506` isnotnullable (Opus 5.5): Docs: benchmark fixes (PR #35)
  - `19c5db9` isnotnullable (Opus 5.5): Docs: the benchmark fixes are PR #36
  - `64fdf89` isnotnullable (Opus 5.5): Docs: PR #36 merged

- **`dd87cc8`** · 2026-12-15 00:51 · isnotnullable (Opus 5.5) · merge of PR #34
  README and the water reflections section show the reflection in all three
  renderers, from the owner's PC.
  - `5c6a9f3` isnotnullable (Opus 5.5): Docs: water reflection shots from all three renderers
  - `0848d5d` isnotnullable (Opus 5.5): Docs: PR #34 merged

- **`e7bc3b7`** · 2026-12-15 00:42 · isnotnullable (Opus 5.5) · merge of PR #33
  Benchmark mode for other machines: a timedemo with `bench_out` writes a
  results file (system, renderers, fps, every frame's time, nothing
  personal); `tools/benchmark` runs every renderer, can open a pull request
  with the file, and `charts.py` draws the charts. Test runs no longer write
  `config.cfg`.
  - `7b48b9f` isnotnullable (Opus 5.5): Benchmark mode: results files, charts, optional upload
  - `16b4b26` isnotnullable (Opus 5.5): Docs: benchmark mode; plan
  - `d9bdb35` isnotnullable (Opus 5.5): Merge main into bench-mode
  - `6a5e5fb` isnotnullable (Opus 5.5): Docs: PR #33 merged

- **`96852ee`** · 2026-12-15 00:39 · isnotnullable (Opus 5.5)
  Plan: rail colours, the mod installer and subtitles kept as Modern-only
  (never on in Pure Q2), review flags cleared; uncapped framerate marked
  done. Changelog: PRs #28, #30, #31 hashes and missing sub-commits.

- **`abd7152`** · 2026-12-15 00:39 · isnotnullable (Opus 5.5) · merge of PR #31
  Water reflections in the software renderer: the same plane, mirrored view
  and fresnel blend as OpenGL and Vulkan, true colour only.
  - `5edbc02` isnotnullable (Opus 5.5): Water reflections in the software renderer
  - `d3ddf76` isnotnullable (Opus 5.5): Docs: water reflections in the software renderer

- **`25f73c2`** · 2026-12-15 00:37 · isnotnullable (Opus 5.5) · merge of PR #30
  Test scenes on fast GPUs: with `fixedtime` every frame is drawn, so a
  screenshot shows the scripted moment instead of a picture from long before.
  - `7b60bb8` isnotnullable (Opus 5.5): Draw every frame under fixedtime
  - `765a326` isnotnullable (Opus 5.5): Docs: PR #30 merged
  - `605adc0` isnotnullable (Opus 5.5): Docs: fixedtime draws every frame; PR #28 hash

- **`c45e31d`** · 2026-12-15 00:17 · isnotnullable (Opus 5.5)
  Changelog: PR #29 merge hash filled in.

- **`62b203a`** · 2026-12-15 00:18 · isnotnullable (Opus 5.5) · merge of PR #29
  Water reflections in OpenGL and Vulkan (`r_reflect`, off by default): one
  water level a frame, the scene drawn again from the mirrored eye with
  everything below the water clipped away, then blended over the water
  with a fresnel term scaled by the water's own translucency. Shared math
  in `ref_shared/r_reflect.{h,c}` for all renderers.
  - `c88c539` isnotnullable (Opus 5.5): Water reflections: shared math and the GL renderer (r_reflect)
  - `94c6266` isnotnullable (Opus 5.5): Water reflections in Vulkan; leave the water's underside out of the mirror
  - `b6b4844` isnotnullable (Opus 5.5): Merge main into water-reflections
  - `a4dbb05` isnotnullable (Opus 5.5): Docs: water reflections
  - `578894a` isnotnullable (Opus 5.5): Docs: water reflections on the GTX 1080 Ti
  - `ef0b631` isnotnullable (Opus 5.5): Merge main into water-reflections; docs: PR #29 merged
- **`6a21845`** · 2026-12-15 00:15 · isnotnullable (Opus 5.5) · merge of PR #28
  Test scenes time the same in every renderer: `waitready` holds a script
  until the map is running, and `wait N` counts real frames. Plan: a
  profiling round against OpenGL comes before the intrinsics pass.
  - `f6dc9da` isnotnullable (Opus 5.5): Test scenes: waitready, and wait N counts real frames
  - `be0db18` isnotnullable (Opus 5.5): Docs: plan a profiling round against OpenGL before the intrinsics pass
  - `b67fe98` isnotnullable (Opus 5.5): Docs: PR #28 merged
  - `9f05cf7` isnotnullable (Opus 5.5): Docs: changelog for the plan update
  - `128db35` isnotnullable (Opus 5.5): Docs: waitready

- **`ad8a2b2`** · 2026-12-14 23:56 · isnotnullable (Opus 5.5)
  Plan: Pure and Modern game DLLs, so gameplay extras can be switched on
  the next map without touching id's game code; scope rule updated to
  match. Changelog: PR #27 hash and sub-commits, times on entries.

- **`dad1d0b`** · 2026-12-14 23:53 · isnotnullable (Opus 5.5) · merge of PR #27
  Renderer parity found with new scripted test scenes (`tools/scenes`):
  translucent surfaces in the software renderer use their own texture
  instead of a 64x64 flowing one (an id bug that hid base1's window emblem),
  particles are the same size in all renderers at every resolution, and
  the software true-colour look holds under water.
  - `924ef1e` isnotnullable (Opus 5.5): Test scenes: setviewpos, hurt, wait N and scripted renderer comparisons
  - `3433983` isnotnullable (Opus 5.5): ref_soft: true colour underwater
  - `8a9595e` isnotnullable (Opus 5.5): Particles are the same size in every renderer and at every resolution
  - `809759f` isnotnullable (Opus 5.5): ref_soft: translucent surfaces use their own texture, not a 64x64 flow
  - `b6621b0` isnotnullable (Opus 5.5): Docs: renderer parity fixes and test scenes
  - `06cd03a` isnotnullable (Opus 5.5): Docs: PR #27 merged, no open pull requests
- **`b881e0b`** · 2026-12-14 23:41 · isnotnullable (Opus 5.5) · merge of PR #8
  Uncapped frame rate: frames drawn at `vid_maxfps` (monitor refresh, none or
  a number) while moves still go to the server at id's rate, so movement
  physics are unchanged. One `vid_vsync` setting for all three renderers
  (Vulkan's adaptive mode is FIFO relaxed); `scr_showfps` counter.
  - `a450c75` isnotnullable (Opus 5.5): Uncapped frame rate: draw rate separate from the move rate
  - `f99ca0a` isnotnullable (Opus 5.5): README: 3.21 base, uncapped frame rate, sound device
  - `9a38ea4` isnotnullable (Opus 5.5): Changelog entry for PR #8
  - `101c372` isnotnullable (Opus 5.5): Merge main into uncapped-fps
  - `c2f3585` isnotnullable (Opus 5.5): Merge main into uncapped-fps (ROADMAP.md folded into this file)
- **`c454a6b`** · 2026-12-14 23:40 · isnotnullable (Opus 5.5)
  Changelog: PR #13 merge hash filled in.
- **`b9f91b0`** · 2026-12-14 23:39 · isnotnullable (Opus 5.5) · merge of PR #13
  Vulkan renderer `ref_vk` (Vulkan 1.1, Pascal GPUs and newer): OpenGL's scene
  code on a Vulkan back end, so it looks and works the same as OpenGL;
  "Vulkan" in the video menu, falls back to OpenGL without a Vulkan driver.
  - `6d1fa3c` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `f8026c2` isnotnullable (Opus 5.5): Merge main into vulkan-renderer (ROADMAP.md folded in)
  - `21da15f` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `ab809d0` isnotnullable (Opus 5.5): Docs: the Vulkan renderer is merged
  - `b593e8f` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `0d35188` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `d25d5f5` isnotnullable (Opus 5.5): ref_vk: don't recreate the swapchain every frame while minimized
  - `a5a8a34` isnotnullable (Opus 5.5): ref_vk: vk_speeds timing; fix vid_fullscreen 0 at startup
  - `0625462` isnotnullable (Opus 5.5): ref_vk: uncapped frame rate with gl_swapinterval 0
  - `4f1cb9e` isnotnullable (Opus 5.5): Docs: Vulkan renderer test results
  - `e666b67` isnotnullable (Opus 5.5): Docs: the Vulkan renderer is PR #13
  - `f6af53d` isnotnullable (Opus 5.5): Add a Vulkan renderer (ref_vk)
- **`82fa057`** · 2026-12-14 23:39 · isnotnullable (Opus 5.5) · merge of PR #25
  The 16:9 console background step is back to sampling on the GPU: on the
  CPU it ran without errors but painted the sides almost black-maroon with a
  hard seam, worse than the GPU result.
  - `834eaf3` isnotnullable (Opus 5.5): Console outpaint: back to GPU sampling
  - `3fab390` isnotnullable (Opus 5.5): Merge main into the PR #25 branch; docs for its merge
  - `208b8e1` isnotnullable (Opus 5.5): Merge main (ROADMAP.md folded in) into the PR #25 branch
- **`c03bc6f`** · 2026-12-14 23:37 · isnotnullable (Opus 5.5) · merge of PR #26
  Docs: ROADMAP.md folded into this file, so there's one living document
  (scope rule, status, plan and backlog, then the topics and changelog);
  ROADMAP.md deleted and every link to it fixed.
  - `aa9e294` isnotnullable (Opus 5.5): Docs: fold ROADMAP.md into MODERN_CHANGES.md
- **`2e941bb`** · 2026-12-14 23:35 · isnotnullable (Opus 5.5)
  Docs audit: ROADMAP Done gains PRs #17 to #20 and #23, in-progress lists
  PR #25; MODERN_CHANGES roadmap summary, open PRs, History and the glass
  note brought up to date.
- **`e307249`** · 2026-12-14 23:27 · isnotnullable (Opus 5.5)
  Roadmap backlog: native-resolution generative cinematic upscale, with
  copyright-safe style references only.
- **`7235bf6`** · 2026-12-14 23:19 · isnotnullable (Opus 5.5)
  Roadmap: "Pure Q2" / "Modern" preset, asked first in first-run setup and
  in the settings menus; every feature must be covered by it.
- **`b767acc`** · 2026-12-14 23:19 · isnotnullable (Opus 5.5)
  Changelog: entries for the two commits below.
- **`8001f9c`** · 2026-12-14 23:18 · isnotnullable (Opus 5.5)
  Changelog: PR #24 merge hash and time filled in.
- **`ffaf18a`** · 2026-12-14 23:18 · isnotnullable (Opus 5.5)
  Roadmap: compass kept (off by default, single player and co-op only); bots
  optional, preferring existing Quake 2 bots with licences checked, plus a
  research goal of learning from recorded demos.
- **`79d5c32`** · 2026-12-14 23:16 · isnotnullable (Opus 5.5) · merge of PR #24
  The help screen's small and dim lettering ("U.S. MARINE", "SECRETS") stays
  legible with AI menu and HUD art on; the 16:9 console background step runs
  Stable Diffusion's sampling on the CPU (VAE tiled on the GPU), after
  single long GPU steps tripped Windows' driver timeout (undone in PR #25).
  - `12b2179` isnotnullable (Opus 5.5): AI menu and HUD art: keep small and dim lettering legible; gentler console outpaint
  - `e191fcc` isnotnullable (Opus 5.5): Changelog: PR #24 number
  - `008b0f8` isnotnullable (Opus 5.5): Merge main into the PR #24 branch
  - `e19f04d` isnotnullable (Opus 5.5): Console outpaint: sample on the CPU
  - `17f482d` isnotnullable (Opus 5.5): Merge main into the PR #24 branch again
- **`a730f43`** · 2026-12-14 23:15 · isnotnullable (Opus 5.5)
  Roadmap: scope rule (no gameplay changes, no scope creep; risky features
  get cut); bots, per-player rail colours, the mod installer, the objective
  compass and subtitles flagged for review.
- **`01986e6`** · 2026-12-14 23:13 · isnotnullable (Opus 5.5)
  Roadmap, multiplayer: railgun trail colours are per player (userinfo,
  relayed by the engine's server, matched to the shooter by the client), still
  with no game DLL change; local colour as the fallback on other servers.
- **`19cb9b2`** · 2026-12-14 23:12 · isnotnullable (Opus 5.5)
  Roadmap, multiplayer: a custom railgun trail colour (`cl_railcolor`),
  client-side only so stock game DLLs and servers still work. Changelog:
  PR #23 hash and times filled in.
- **`5823314`** · 2026-12-14 23:03 · isnotnullable (Opus 5.5) · merge of PR #23
  Software renderer, true colour: glass is drawn at the texture's own
  brightness like GL instead of lit by its lightmap, so its pattern and
  what's behind it show through (base1's window panel).
  - `b8792d3` isnotnullable (Opus 5.5): Docs: glass fix, PR #20 hash
  - `da71c65` isnotnullable (Opus 5.5): ref_soft: true-colour glass is unlit, like GL
- **`8084a84`** · 2026-12-14 23:01 · isnotnullable (Opus 5.5) · merge of PR #20
  New `test_background` launch option so automated test runs don't take
  focus, cover the screen or grab the mouse while the PC is in use. Docs:
  v24 fps (68.7 with the filter on, 123.2 off); README gets the same frame
  side by side in software, OpenGL and Vulkan.
  - `db724a2` isnotnullable (Opus 5.5): README: the same frame in software, OpenGL and Vulkan
  - `b69843d` isnotnullable (Opus 5.5): Docs: v24 fps (threaded particles: 68.7 with the filter on)
  - `7160582` isnotnullable (Opus 5.5): Docs: test_background, PR #18 hashes
  - `dac3737` isnotnullable (Opus 5.5): sdl: test_background keeps test runs out of the way
- **`b4d7774`** · 2026-12-14 22:52 · isnotnullable (Opus 5.5) · merge of PR #22
  AI textures keep their fine grain: results that lost over 30% of the
  original's contrast get it back by back-projection. HUD icons where the AI
  invents content, the space sky, the explosion skin and warp liquids keep
  the original.
  - `abf66f7` isnotnullable (Opus 5.5): AI textures: restore lost grain, keep originals where the AI invents content
- **`1d6f89b`** · 2026-12-14 22:48 · isnotnullable (Opus 5.5) · merge of PR #21
  AI menu and HUD art keeps AI upscaling on text pics too: the AI paints the
  background and the original's text, digits and outlines are drawn with
  the pixel-exact Scale4x, so nothing falls back to the plain original.
  - `f88b1b1` isnotnullable (Opus 5.5): AI menu and HUD art: text-safe hybrid instead of falling back
  - `3e208df` isnotnullable (Opus 5.5): Changelog: PR #21 number
- **`80d8528`** · 2026-12-14 22:44 · isnotnullable (Opus 5.5) · merge of PR #19
  AI menu and HUD art: pics whose text the AI misspelt or smeared (quit
  screen credits, help, inventory, menu banners and items, HUD digits,
  console font) or whose detail it lost keep the original; the upscale
  script handles Windows PowerShell 5.1's stderr handling.
  - `58890f2` isnotnullable (Opus 5.5): AI menu and HUD art: keep the original where the AI reads worse
- **`4be9065`** · 2026-12-14 22:40 · isnotnullable (Opus 5.5) · merge of PR #18
  The cinematics upscale script works under Windows PowerShell 5.1, which
  stops a script when a tool like ffmpeg prints a warning. It now also stops
  with a clear message if a video's frames or audio fail to extract.
  - `a33dfce` isnotnullable (Opus 5.5): upscale.ps1: run under Windows PowerShell 5.1
- **`b3865b0`** · 2026-12-14 22:20 · isnotnullable (Opus 5.5) · merge of PR #6
  Optional AI-upscaled textures: two OpenGL video menu options (world
  graphics; menu and HUD art), off by default, using replacements made locally
  from the original paks with `tools/upscale-textures`, plus an AI-extended
  16:9 console background.
  - `89a3610` isnotnullable (Opus 5.5): upscale-textures.ps1: don't overwrite -Model with the SD model path
  - `931ff28` isnotnullable (Opus 5.5): Widescreen console background painted by AI (16:9)
  - `0dc3ba0` isnotnullable (Opus 5.5): q2texprep: keep each texture's average colour
  - `6ab14c0` isnotnullable (Opus 5.5): AI-upscaled textures: two video menu options and the upscale tool
- **`6dd3f02`** · 2026-12-14 22:15 · isnotnullable (Opus 5.5) · merge of PR #17
  CI: the macOS build uploads its files again (retry when GitHub's artifact
  service times out), runs for `main` and on demand only, and a newer push
  cancels the older run of the same branch, so the macOS queue no longer
  clogs. Actions updated to checkout v6 and upload-artifact v7.
  - `c123ec4` isnotnullable (Opus 5.5): CI: retry the macOS upload; macOS on main only; cancel superseded runs
  - `ca76729` isnotnullable (Opus 5.5): Changelog: PR #17 number and commit hash
- **`702a7b0`** · 2026-12-14 22:12 · isnotnullable (Opus 5.5) · merge of PR #16
  Docs refresh: every .md checked against `main`. Changelog completed (every
  commit listed, times on every entry); roadmap, README feature list, open
  PR summaries, History and CI notes brought up to date.
  - `688f3af` isnotnullable (Opus 5.5): Docs: refresh all .md files against main
  - `45f4d96` isnotnullable (Opus 5.5): Changelog: PR #16 number and commit hash
- **`14fe2b8`** · 2026-12-14 22:06 · isnotnullable (Opus 5.5)
  Changelog: PR #15 hashes filled in.
- **`e3ab6d8`** · 2026-12-14 22:06 · isnotnullable (Opus 5.5) · merge of PR #15
  Software renderer: true-colour particles are drawn on the render threads
  with a lookup table for the soft edge instead of a square root per pixel;
  scaled 2D pictures and stretched pictures copy repeated rows. New
  `test_label` cvar labels automated test runs on screen.
  - `e2c05ac` isnotnullable (Opus 5.5): client: test_label cvar draws a label for automated test runs
  - `3a57ca6` isnotnullable (Opus 5.5): Docs: v22 fps, threaded particles, PR #14 hash
  - `fd91dc2` isnotnullable (Opus 5.5): ref_soft: thread true-colour particles, faster scaled 2D blits
- **`0e1976a`** · 2026-12-14 21:33 · isnotnullable (Opus 5.5) · merge of PR #14
  Software renderer, true colour: particles and translucent models no longer
  write depth, so their transparent edges can't hide sprites behind them.
  The end-of-view pass for screen tints only runs while a tint is on screen.
  - `13ab4fb` isnotnullable (Opus 5.5): ref_soft: skip the end-of-view true-colour pass when nothing is tinted
  - `87467f2` isnotnullable (Opus 5.5): ref_soft: translucent edges no longer hide sprites behind them
  - `dae67f5` isnotnullable (Opus 5.5): Changelog: PR #14 view-pass commit
  - `b2edd21` isnotnullable (Opus 5.5): Changelog: PR #14; fill in the PR #3 merge hash
- **`0bb197b`** · 2026-12-14 21:10 · isnotnullable (Opus 5.5) · merge of PR #3
  Software renderer: `sw_texfilter 1` gives a true-colour, GL-like look
  (coloured light, bilinear filtering, 32-bit blending) for everything in the 3D
  view; rendering is multithreaded and CPU-topology-aware, with the main thread
  on the fastest core; built-in profiler. timedemo demo1 at 1440p on a 2990WX:
  123 fps with the filter off (52.7 before) and 66 fps with it on.
  - `27f257c` isnotnullable (Opus 5.5): Docs: rewrite the software renderer texture filter and threading notes
  - `31344b0` isnotnullable (Opus 5.5): Roadmap: v18/v20 fps and the v18 core-count sweep
  - `df1a3c4` isnotnullable (Opus 5.5): ref_soft: fix crash on polygons whose right edge clamps to no rows
  - `7cd9ec0` isnotnullable (Opus 5.5): ref_soft: view blend on the 3D view only; keyed texels in translucent models
  - `758b5fc` isnotnullable (Opus 5.5): Roadmap: software renderer (PR #3) and renderer-switch fix (PR #5) done
  - `c14cc36` isnotnullable (Opus 5.5): sw_profile: list every loaded module
  - `f9b4616` isnotnullable (Opus 5.5): ref_soft: GL parity for view blend, model light colour, alpha, sky
  - `a0b05d0` isnotnullable (Opus 5.5): ref_soft: skip spans outside a band; pin main thread to the fastest core
  - `e50b97d` isnotnullable (Opus 5.5): ref_soft: true colour for sprites, beams, water, sky, particles, translucency
  - `0866914` isnotnullable (Opus 5.5): ref_soft: auto affinity uses all fast cores; sw_profile_auto
  - `48cfe06` isnotnullable (Opus 5.5): ROADMAP: PR #3 status
  - `4c4e54b` isnotnullable (Opus 5.5): ref_soft: write true-colour screenshots in the background
  - `1674815` isnotnullable (Opus 5.5): ref_soft: parallel opaque alias spans; built-in sampling profiler
  - `a939625` isnotnullable (Opus 5.5): ref_soft: topology-aware render thread pool (sw_threadaffinity)
  - `37ca71a` isnotnullable (Opus 5.5): ref_soft: true-colour alias models and screenshots
  - `ed5dcbf` isnotnullable (Opus 5.5): ref_soft: fill surface caches in parallel; fix view edge strips
  - `8b8debb` isnotnullable (Opus 5.5): ref_soft: multithread world spans and frame conversion
  - `a56af62` isnotnullable (Opus 5.5): ref_soft: true-colour world surfaces with bilinear filtering
  - `6af49b0` isnotnullable (Opus 5.5): Changelog: PR #3 docs commit
  - `33e8e54` isnotnullable (Opus 5.5): Changelog: PR #3 roadmap fps commit
  - `38147f9` isnotnullable (Opus 5.5): Changelog: PR #3 entry on the rewritten history
  - `ae46eb6` isnotnullable (Opus 5.5): Changelog: PR #3 polygon crash fix
- **`8f676dc`** · 2026-12-14 21:09 · isnotnullable (Opus 5.5)
  Roadmap: the emulator library is named bridge32.
- **`ca8b8c8`** · 2026-12-14 21:06 · isnotnullable (Opus 5.5)
  Roadmap backlog: 64-bit Windows build with a 32-bit mod compatibility layer
  (embedded x86-32 emulator as a separate, permissively licensed library).
- **`d5289ac`** · 2026-12-14 21:01 · isnotnullable (Opus 5.5) · merge of PR #12
  Docs: the cinematics section describes the frame timing from PR #9 and the
  real upscale pipeline (ffmpeg encode), and the history lists PR #9.
  - `b04be79` isnotnullable (Opus 5.5): Docs: describe the cinematic timing fix and the ffmpeg encode step
- **`fd9fff4`** · 2026-12-14 20:55 · isnotnullable (Opus 5.5)
  History rewritten so the six PR merges made through GitHub are stamped in
  UTC and authored isnotnullable (Opus 5.5); code unchanged. Changelog
  hashes updated to the new history.
- **`6781930`** · 2026-12-14 20:52 · isnotnullable (Opus 5.5)
  Docs: changelog notes on merges; merges are now done locally in UTC.
- **`981775f`** · 2026-12-14 20:52 · isnotnullable (Opus 5.5)
  Docs: added this per-commit changelog, backfilled for every commit on `main`.
- **`daae689`** · 2026-12-14 20:45 · isnotnullable (Opus 5.5) · merge of PR #9
  HD/AI cinematics stay in sync with their audio when the video skips
  unchanged frames (frame numbers from Ogg granule positions). The upscale
  tool encodes with ffmpeg again, and the separate `ogvenc` build is removed.
  - `621c779` isnotnullable (Opus 5.5): Ogg video: take frame numbers from granule positions; drop ogvenc
- **`ec591e7`** · 2026-12-14 20:35 · isnotnullable (Opus 5.5) · merge of PR #5
  Fixes "Bad modeltype" after switching renderer mid-game: temp-entity
  effects that point at the old renderer's models are cleared on renderer change.
  - `35c3eef` isnotnullable (Opus 5.5): Fix "Bad modeltype" after switching renderer mid-game
- **`3ca55c8`** · 2026-12-14 20:29 · isnotnullable (Opus 5.5) · merge of PR #7
  Brings the base from id's 3.19 up to 3.21 (pitch wrap on spawn, F-keys in
  demos, flowing translucent surfaces, colour shells, GL_ARB_multitexture and
  more). The version string now shows `v3.21 modern r<N> <hash>`.
  - `5584e71` isnotnullable (Opus 5.5): Docs: PR number for the 3.21 update
  - `043ec5c` isnotnullable (Opus 5.5): Bring the base up to id's 3.21 release; build id in the version
- **`e64c223`** · 2026-12-14 20:22 · isnotnullable (Opus 5.5) · merge of PR #4
  Sound output device selection in Options and with `s_device`/`s_devices`;
  falls back to the default device when one is unplugged. Enter confirms the
  quit screen.
  - `af46bf0` isnotnullable (Opus 5.5): Roadmap: sound device selection in review
  - `8b50636` isnotnullable (Opus 5.5): Quit screen: Enter confirms, like Y
  - `944b2f7` isnotnullable (Opus 5.5): Choose the sound output device
- **`0647ca0`** · 2026-12-14 20:20 · isnotnullable (Opus 5.5)
  Roadmap: rendering work moves first (Vulkan, then water reflections, then
  the software renderer SIMD pass), ahead of multiplayer.
- **`aaf70ca`** · 2026-12-14 19:59 · isnotnullable (Opus 5.5)
  Roadmap: software renderer fps by core count chart (v17 sweep, 1 to 32 cores,
  1440p and 1080p).
- **`b520be1`** · 2026-12-14 19:48 · isnotnullable (Opus 5.5)
  Docs: MODERN_CHANGES.md reorganized by topic with a cvar reference and
  roadmap summary; README refreshed; SIMD pass added to the roadmap.
- **`6e49bcc`** · 2026-12-14 19:33 · isnotnullable (Opus 5.5)
  Roadmap: software renderer fps chart and benchmark tables.
- **`d4d0831`** · 2026-12-14 19:31 · isnotnullable (Opus 5.5) · merge of PR #1
  Cinematics menu: classic, HD remaster (read from your own Steam install) or
  AI-upscaled videos (made locally from the original `.cin` files). Ogg
  Theora/Vorbis playback in both renderers, plus the upscale tools.
  - `7f6640e` isnotnullable (Opus 5.5): Time Ogg frames by frame number; encode with Xiph's encoder; save cin cvars
  - `fcc5131` isnotnullable (Opus 5.5): Re-create the GL cinematic texture after vid_restart; fix upscale.sh
  - `331b6dd` isnotnullable (Opus 5.5): Add tools to make AI-upscaled cinematics from the original .cin files
  - `24ed5b6` isnotnullable (Opus 5.5): Add HD and AI-upscaled cinematics (Ogg Theora playback)
  - `80c3ae5`, `67a5264`: earlier copies of `7867608` and `79b9677`, from
    before those commits were re-tagged. Same changes; they came back in
    through this branch's history.
- **`2de81cc`** · 2026-12-14 19:24 · isnotnullable (Opus 5.5) · merge of PR #2
  SDL3 platform layer for Windows, macOS and Linux; 64-bit macOS/Linux builds;
  Windows and macOS CI.
  - `2778691` isnotnullable (Opus 5.5): Roadmap: SDL3 layer done; cap the macOS CI job at 45 minutes
  - `b30e851` isnotnullable (Opus 5.5): CI: build macOS on an Intel runner
  - `c37d8d4` isnotnullable (Opus 5.5): Build fixes for clang/macOS, CI for Windows and macOS, docs
  - `5159909` isnotnullable (Opus 5.5): Fix 64-bit crashes in the software renderer
  - `af50398` isnotnullable (Opus 5.5): Port the platform layer to SDL3
- **`5423e82`** · 2026-12-14 18:58 · isnotnullable (Opus 5.5)
  Roadmap: in-progress items as a table with PR links and status.
- **`b0f8c26`** · 2026-12-14 18:25 · isnotnullable (Opus 5.5)
  Added ROADMAP.md: done, in progress, planned and backlog.
- **`7867608`** · 2026-12-14 17:53 · isnotnullable (Opus 5.5)
  Removed id's shipped config, sample savegame and a NeXT object file so the
  tree is source only.
- **`79b9677`** · 2026-12-14 17:53 · isnotnullable (Opus 5.5)
  The v8 modernization: CMake build, borderless fullscreen, widescreen modes
  and Hor+ FOV, sharp UI scaling, software renderer crash fixes and speed-ups,
  cinematic aspect and smoothing, the missing-sound fixes, modern defaults.
- **`7bf551e`** · 2026-12-14 17:17 · isnotnullable
  Imported id Software's Quake 2 GPL source, unmodified.
