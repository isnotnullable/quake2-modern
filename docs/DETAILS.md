# quake2-modern in detail

The specifics behind the [README](../README.md): how to build and install it,
what each feature does and which settings control it, and the tools that come
with it. For the design notes behind each change, benchmark results, status,
plan and the per-commit changelog, see
[MODERN_CHANGES.md](../MODERN_CHANGES.md), the project's living document. Each
section below links to its full write-up there. Where the project stands and
what's left: [Status](../MODERN_CHANGES.md#at-a-glance) and
[Plan](../MODERN_CHANGES.md#whats-left-at-a-glance).

## Contents

1. [Building](#building)
2. [Installing and game data](#installing-and-game-data)
3. [Choosing a renderer](#choosing-a-renderer)
4. [Display and frame rate](#display-and-frame-rate)
5. [Software renderer](#software-renderer)
6. [Vulkan renderer](#vulkan-renderer)
7. [Water reflections](#water-reflections)
8. [AI-upscaled textures](#ai-upscaled-textures)
9. [Cinematics](#cinematics)
10. [Sound, input and modern defaults](#sound-input-and-modern-defaults)
11. [Settings menus and the Pure Q2 / Modern preset](#settings-menus-and-the-pure-q2--modern-preset)
12. [The Modern game and Modern extras](#the-modern-game-and-modern-extras)
13. [Mods](#mods)
14. [Starting a multiplayer game](#starting-a-multiplayer-game)
15. [Hosting a multiplayer game](#hosting-a-multiplayer-game)
16. [32-bit mods in a 64-bit engine](#32-bit-mods-in-a-64-bit-engine)
17. [Discord](#discord)
18. [Invite links and finding the game data](#invite-links-and-finding-the-game-data)
19. [Tools](#tools)
20. [Testing and CI](#testing-and-ci)
21. [Known limitations](#known-limitations)

## Building

CMake builds everything: the engine, the three renderers, the game library,
the Modern game library, id's Capture the Flag game library, `q2texprep`
(the texture tool) and, in 64-bit builds, `q2onnx` (runs the texture tool's
game-texture models). It needs SDL3. The full list of build
commands for every platform, cross-builds included, is in
[MODERN_CHANGES.md: Building](../MODERN_CHANGES.md#building). In short:

* **Windows (64-bit, Visual Studio 2019/2022):** unpack
  `SDL3-devel-<ver>-VC.zip` from the
  [SDL releases](https://github.com/libsdl-org/SDL/releases), then
  `cmake -S . -B build -A x64 -DSDL3_DIR=C:/path/SDL3-<ver>/cmake` and
  `cmake --build build --config Release`.
* **macOS or Linux** with SDL3 installed (`brew install sdl3` on macOS):
  `cmake -S . -B build && cmake --build build`.
* **Windows from Linux** with MinGW-w64: `cmake/mingw-x86_64.cmake` builds the
  64-bit release build with bridge32 (`cmake/mingw-i686.cmake` still builds
  the old 32-bit layout, which is not shipped).

Every build has the engine's test tools (the `capture` command and the
timedemo results file `bench_out`) unless it is configured with
`-DQ2_TEST_TOOLS=OFF`, as the release build is: a server can send a player
console commands, and these tools can run a program or write files at any
path, so a released game leaves them out
([MODERN_CHANGES.md: Building](../MODERN_CHANGES.md#building)).

Every build pins what the compiler and CPU really do where the C standard
says "undefined" (wrapping overflow, no strict aliasing, null checks kept),
so the optimizer can't delete code on that account; the flags and why are in
[MODERN_CHANGES.md: Real-world behaviour](../MODERN_CHANGES.md#real-world-behaviour-not-undefined-behaviour).

The output lands in `build/release/`, laid out like an install. You don't
have to build it yourself: CI builds every push to `main`, and the zips are
under the Artifacts of each
[build run](https://github.com/isnotnullable/quake2-modern/actions/workflows/build.yml?query=branch%3Amain).

## Installing and game data

This repository holds source code only. To play you need the game data
(`baseq2/pak0.pak` and so on) from a copy of Quake 2 that you own.

* Copy the build next to the `baseq2` folder of your copy of the game. The
  game library (`gamex86.dll`, `game.dll`, `game.so` or `game.dylib`) goes
  into `baseq2/`. On Windows, `SDL3.dll` sits next to `quake2.exe`. The
  build's `modern/` (the Modern game) and `ctf/` (id's Capture the Flag
  code) folders go next to `baseq2/`, and `modlist.txt` (the mod
  installer's list) next to `quake2.exe`.
* The first start applies the modern defaults (WASD, mouselook, borderless
  fullscreen at desktop resolution) on top of any existing config. After that
  they are ordinary settings.
* HD cinematics are read from your own copy of the 2023 remaster. AI-upscaled
  cinematics and textures are made on your own PC from your own game files
  with the tools below. None of these are stored in this repository, and the
  files you make should stay on your machine.

## Choosing a renderer

Video > renderer, or `vid_ref` in the console: `soft`, `gl` or `vk`.

| Renderer | Best for | Notes |
|---|---|---|
| Software (`soft`) | the original 1997 look, or a GL-like look on the CPU | Multithreaded across every core. `sw_texfilter 1` gives the true-colour look. |
| OpenGL (`gl`) | most PCs | The reference look for the other two. |
| Vulkan (`vk`) | GPUs with a Vulkan 1.1 driver | OpenGL's own scene code on Vulkan, so it looks the same. Falls back to OpenGL without a driver. |

The same frame (base1) at 2560x1440 in each renderer, software with the
true-colour look:

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| [![Software renderer, true colour](compare/base1-soft.jpg)](compare/base1-soft.jpg) | [![OpenGL renderer](compare/base1-gl.jpg)](compare/base1-gl.jpg) | [![Vulkan renderer](compare/base1-vk.jpg)](compare/base1-vk.jpg) |

These shots were taken before
[PR #27](https://github.com/isnotnullable/quake2-modern/pull/27): in them the
software renderer's glass panel on the right is missing its emblem, which it
now shows like OpenGL and Vulkan.

## Display and frame rate

Full write-up: [Display](../MODERN_CHANGES.md#display) and
[High-resolution UI](../MODERN_CHANGES.md#high-resolution-ui).

| Setting | Default | What it does |
|---|---|---|
| `vid_fullscreen` | 2 | 0 windowed, 1 exclusive fullscreen, 2 borderless. Alt+Enter switches between windowed and the last fullscreen style. |
| `sw_mode` / `gl_mode` | 25 | Modes 10 to 24 are widescreen (16:9, 16:10, 21:9), 25 is the desktop size, -1 is `r_customwidth` x `r_customheight`. Modes 0 to 9 are unchanged. |
| `vid_vsync` | 0 | 0 off, 1 on, 2 adaptive. One setting for every renderer. |
| `vid_maxfps` | -1 | Frames drawn per second: -1 the monitor's refresh rate, 0 no limit, or a number. |
| `cl_async` | 1 | Draws frames apart from the moves sent to the server, which still go at id's rate, so movement physics are unchanged. 0 is id's behaviour. |
| `scr_showfps` | 0 | Frame rate counter in the top right corner. |
| `cl_horplus` | 1 | `fov` is the horizontal FOV of a 4:3 view; wider screens see more at the sides. |
| `scr_uiscale` | 0 | Menus, HUD and console scaled by a whole number (1080p 2x, 1440p 3x, 2160p 4x), pixel-sharp. 0 automatic, N forces a scale. |
| `sw_keepaspect` | 1 | Software renderer: bars instead of stretching when the frame is scaled to the window. |

## Software renderer

Full write-up: [Software renderer](../MODERN_CHANGES.md#software-renderer),
with its [performance numbers](../MODERN_CHANGES.md#software-renderer-performance).

* **Crash fixes** in id's software renderer, and a resolution limit raised
  from 1600x1200 to 5120x2880.
* **True-colour look** (`sw_texfilter 1`, Video > texture look):
  coloured lighting on walls and models with OpenGL's brightness, and models
  drawn as OpenGL draws them (`sw_lightcurve 1`; 0 is the brighter 8-bit curve
  and the classic model skins), bilinear textures, soft round particles, blended
  translucency, 24-bit skies and true-colour screenshots, like OpenGL. The
  menus, HUD and console stay pixel-sharp. 0 is the classic 8-bit look,
  2 the older ordered-dither smoothing.
* **Multithreading** across every logical CPU, aware of the CPU's layout
  (core types, L3 groups, NUMA nodes), with the main thread on the fastest
  core:

  | Setting | Default | What it does |
  |---|---|---|
  | `sw_threads` | 0 | 0 every logical CPU (up to 32), 1 single-threaded, N threads (up to 64) |
  | `sw_threadaffinity` | 0 | Thread placement on Windows 10+: 0 auto, 1 unpinned, 2 one L3 group, 3 one NUMA node, 4 physical cores, 5 every logical CPU |
  | `sw_maincore` | -1 | Main thread's core: -1 the fastest, -2 not pinned, N a logical CPU |
  | `sw_simd` | -1 | SIMD for the hottest loops, the same pixels as C: -1 the fastest this CPU has, timed at start-up; 0 C; 1 SSE2 (with SSE4.1 where present); 2 AVX2 |

* **Profiler:** `sw_profile [seconds]` writes `swprof.txt` with samples from
  every thread, and `+set sw_profile_auto N` profiles the first N seconds of a
  map.

## Vulkan renderer

Full write-up: [Vulkan renderer](../MODERN_CHANGES.md#vulkan-renderer).

* `ref_vk` builds OpenGL's scene code a second time on a Vulkan back end, so
  it has everything OpenGL has, the AI-upscaled textures and water
  reflections included. It was checked pixel for pixel against OpenGL on six
  maps.
* It needs a Vulkan 1.1 driver (GeForce 600, Radeon HD 7000, recent Intel and
  newer). No Vulkan SDK is needed to build or run it.
* `vk_device N` picks a GPU from the console list (-1 prefers a discrete GPU),
  `vk_validation 1` turns on the Khronos validation layer (needs the Vulkan
  SDK), and `vk_speeds 1` prints a frame time breakdown every 200 frames.
* Video > sync every frame (`gl_finish 1`) waits for the GPU each frame,
  for less input lag, in OpenGL and Vulkan alike. Only OpenGL has
  "8-bit textures", an old OpenGL extension that GPUs since about 2004 lack.

## Water reflections

Full write-up: [Water reflections](../MODERN_CHANGES.md#water-reflections).

`r_reflect 1` (off by default) makes water mirror the room above it in every
renderer; the software renderer needs the true-colour look on. One water
level a frame reflects, blended with a fresnel term and rippled with the
water's own warp. `r_reflect_scale` (0.5) sets the reflection image's size as
a share of the view. base2, the same frame in each renderer:

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| [![Software renderer, water reflection](compare/water-reflect-soft.jpg)](compare/water-reflect-soft.jpg) | [![OpenGL renderer, water reflection](compare/water-reflect-gl.jpg)](compare/water-reflect-gl.jpg) | [![Vulkan renderer, water reflection](compare/water-reflect-vk.jpg)](compare/water-reflect-vk.jpg) |

## AI-upscaled textures

Full write-up, with before and after examples:
[AI-upscaled textures](../MODERN_CHANGES.md#ai-upscaled-textures).
How to make them: [tools/upscale-textures](../tools/upscale-textures) (`-Gui` opens a window with the options: AI model, including ones trained on game textures and one per kind of art, 2x or 4x, sharpening, grain, lettering, console background size, and a preview page to compare them before the full run).

Two options in the Video menu, both off by default:

* **world graphics** (`r_upscaled 1`): wall textures, skies, model and player
  skins and sprites at 4x in OpenGL and Vulkan. In the software renderer, with
  the true-colour look on, walls near the camera at 2x and model skins at 4x.
* **menu and HUD art** (`r_upscaled_pics 1`): menus, HUD and console art in
  every renderer (software: true colour). Lettering is drawn from the
  original, smoothly scaled, so it is never misspelt or smeared; the console
  and menu font is the original's glyphs with sharp, smooth outlines. Signs
  and other lettering on walls and skins keep the original's letters too. On wide
  screens the console background is a 16:9 version instead of a stretched one.

The files are made on your own PC from your own pak files with Real-ESRGAN
(or the game-texture models, through `q2onnx`) and `q2texprep`, and read from `baseq2/upscaled/`. Anything without an
upscaled version keeps the original. Where the AI invents detail or loses the
original's grain, the tool keeps or restores the original.

## Cinematics

Full write-up: [Cinematics](../MODERN_CHANGES.md#cinematics).
How to make the AI versions: [tools/upscale-cinematics](../tools/upscale-cinematics).

Options > cinematics (`cin_mode`) picks which version plays:

* **classic** (0, default): the original 320x240 videos, at the right aspect
  ratio, smoothly scaled (`cin_smooth`) and cross-faded between frames to
  soften the 14 fps judder (`cin_blend`).
* **HD remaster** (1): the 2023 remaster's 1080p videos, played straight from
  your own Steam install (or `cin_hdpath`), nothing copied.
* **AI upscaled** (2): 28 fps at your desktop resolution (or any size you
  pick), made from the original videos only, on your own PC.

When the chosen version is missing, the classic video plays. Options >
cinematics > watch a cinematic lists every video found and plays the one you
pick with these settings, to check how they look.

## Sound, input and modern defaults

Full write-up: [Sound](../MODERN_CHANGES.md#sound) and
[Input and modern defaults](../MODERN_CHANGES.md#input-and-modern-defaults).

* The long-missing sound effects are back (a bug in id's C mixer silenced
  every effect), menu sounds no longer drop out on modern Windows, and
  `s_khz 44` and `48` work.
* Options > sound device picks the output device (`s_devices` lists them,
  `s_device` sets one). "default" follows the system's default.
* Keys are read by position, so the console key is the one under Esc on any
  layout. The mouse uses raw input, turns the same at every frame rate, and
  mouse buttons 4 and 5 can be bound.
* Modern defaults: WASD, Space jumps, Ctrl or C crouches, Shift walks, mouse
  1 fires, wheel switches weapons, mouselook and always run on, crosshair on,
  `fov 90` with Hor+. `moderndefaults` in the console applies them again.

## Settings menus and the Pure Q2 / Modern preset

Full write-up: [Settings menus](../MODERN_CHANGES.md#settings-menus).

* **Options** is a hub: the preset, the game code (once the Modern game is
  installed), and pages for sound, controls, video, cinematics, the interface
  and mods. Every row explains itself on the bottom line.
* **Video** is one page for all three renderers. It shows the chosen
  renderer's options and applies them when you leave it (Esc); a change that
  needs a renderer restart closes the menus. In software, turning on water
  reflections or either AI option switches the texture look to true colour,
  which they need.
* **The preset** sets every look and gameplay option in one step:
  **Pure Q2** turns every modern extra off (the original 8-bit look in
  software, classic cinematics, id's game code, id's blue rail trails);
  **Modern** turns the looks on (true colour, AI art where you made it, HD
  cinematics where you have them, the smooth menu logo, Discord Rich
  Presence) and switches to the Modern game when it is installed. Display settings (resolution,
  fullscreen, vsync, frame rate, menu size, Hor+) are not part of it.
  `preset pure` and `preset modern` do the same from the console, and the
  menu says "custom" once you change one of them yourself.

## The Modern game and Modern extras

Full write-up: [Modern game](../MODERN_CHANGES.md#modern-game).

The **Modern game** (`modern/`) is id's game code built a second time with
extras added; the Pure game in `baseq2/` stays id's code, untouched. Pick it
with Options > game code or the Modern preset; it applies when you next start
or load a game. These are Modern only and off in Pure Q2:

| Option | Where | What it does |
|---|---|---|
| Objective compass (`cl_compass`) | Options > interface | Modern game: "exit: ahead, left" at the top of the HUD, pointing to the nearest exit to a level you haven't been to yet. Never in deathmatch. |
| Railgun colour (`cl_railcolor`) | Options > interface | Your rail trail's colour (9 choices). Everyone on a server running this engine sees your trails in it; on other servers all trails are your colour. |
| Subtitles (`cl_subtitles`) | Options > interface | Spoken lines and cinematics as text. The text is made on your own PC from your own game files with [tools/subtitles](../tools/subtitles). |
| Spinning logo (`m_smoothspin`) | Options > interface | The main menu's turning Quake logo turns smoothly at the display's frame rate instead of id's 10 frames a second. |

## Mods

Full write-up: [Mod installer](../MODERN_CHANGES.md#mod-installer).

Options > mods (Modern only) lists the mods in `modlist.txt` with what each
needs. Install downloads a mod in the background, refuses any file whose
SHA-256 doesn't match the list, and unpacks it into the mod's own folder;
remove deletes only the files it installed; play this mod switches to it for
your next game. The console has `mods`, `mod_install <id>`, `mod_remove <id>`
and `mod_cancel`. The first ten mods are listed, but their download links are
still being filled in, so most show "not available yet". id's Capture the
Flag game code comes with the build and needs only id's CTF `pak0.pak` in
`ctf/`.

## Starting a multiplayer game

Multiplayer > start network server: pick the game type first (deathmatch,
or cooperative to play the campaign together), then the kind of map
(deathmatch arenas, campaign levels, capture the flag, other maps you added)
and the map by name. Every map in your game folders is listed, id's
deathmatch maps included, which id's own list left out.

## Hosting a multiplayer game

Full write-up: [Hosting a multiplayer game](../MODERN_CHANGES.md#hosting-a-multiplayer-game).

When you start a game for more than one player, the game asks your router to
open the server's UDP port (27910) to your PC, by UPnP or NAT-PMP, so nobody
has to set up port forwarding. A few seconds after you are in the game, a
notice at the top of the screen says where others can join
("Others can join you at *address*:27910"), or what to do if the router
couldn't help: UPnP is off, the router refused, another PC has the port, or a
second router or your provider's shared address (CGNAT) is in the way. The
port is closed again when the server stops.

The start-server menu's **open router port** option (`net_upnp`, on by
default) turns it off. `portmap` in the console shows the result again and
`portmap retry` asks the router again.

## 32-bit mods in a 64-bit engine

Full write-up: [32-bit mods in a 64-bit engine](../MODERN_CHANGES.md#32-bit-mods-in-a-64-bit-engine-bridge32).

Windows releases are 64-bit (from 2026-12-17; the first release, r490, was
32-bit). The 64-bit build takes the game from the first game folder that has
one, the mod's and then baseq2's. There a native 64-bit `game.dll` comes
first, and a 32-bit `gamex86.dll` second, which it runs through
[bridge32](https://github.com/isnotnullable/bridge32), a separate
MIT-licensed x86-32 emulator. So a mod that ships only `gamex86.dll` runs
it. `sv_bridge32 1` uses the `gamex86.dll` even when a native game is in the
same folder (from the next map).

A bridged mod sees the game folder as its own, as under id's `quake2.exe`,
and reads anything in it, but it can write only in its own mod folder and
never a program file (`.dll`, `.exe`, `.so` and the like), so it can't
replace the engine or plant a library for it. A mod that hands the engine a
bad entity count or pointer stops with a game error instead of crashing.

The bridged game matches the native one frame for frame on base1, base2 and
jail1. The game code costs about 2.1x to 2.4x native with bridge32's 1.0
candidate (its PR #43; 2.6x to 3.1x with the older PR #17), well under 0.2 ms
a server frame; the PR #53 the build now fetches is the same speed within a
cloud container's noise.
`gamebench <frames> [file]` on a dedicated server measures that on a scripted
run and checksums the world every frame.

Q2 Modern is 64-bit first, and bridge32 is only for mods that exist as old
binary-only 32-bit DLLs. A mod whose source is under a compatible licence is
built as a native 64-bit game library by CI instead (id's Capture the Flag
already is; Gloom is next: the full regression of the x64 build it waited for
has passed).

Real mods: Gloom 1.5a runs bridged. The original Action Quake 2 (TNG 2.81)
DLL stops at startup because it needs Winsock, which the pinned bridge32
has only as an optional add-on that this build doesn't enable yet.

## Discord

Full write-up: [Discord integration](../MODERN_CHANGES.md#discord-integration).

Optional, off by default, and not yet checked against the real Discord app.
The game talks to the Discord app over its local connection; no Discord SDK
is linked, so the engine stays GPL.

* Set it in Options > interface > Discord, or with `cl_discord`.
* `cl_discord 1` shows what you're playing on your Discord profile: menus,
  single player and skill, deathmatch or co-op when hosting, multiplayer,
  the map, players in the server and time on the map.
* `cl_discord 2` also offers Join (friends click it and their game connects
  to your server, starting it if needed on Windows and Linux) and Ask to
  Join (the request shows on screen; answer with `discord_accept` or
  `discord_decline`, which can be bound to keys). Only a public server
  address is ever offered, never a password; when hosting, set
  `cl_discord_address` to your public address.
* The game shows up in Discord as "q2-modern", the project's Discord
  application (`cl_discord_appid`). `discord_status` shows the state.
* `cl_discord 3` ("Join link" in the menu) shows "Join game" and "Get Q2
  Modern" buttons on your profile instead of Join: they open the
  [invite page](#invite-links-and-finding-the-game-data), so friends without
  Q2 Modern can join too.
* Invites are sent from Discord's own app; there's no friends list in the
  game.

## Invite links and finding the game data

Full write-up: [Invite links and the friend download](../MODERN_CHANGES.md#invite-links-and-the-friend-download).

* `invite` copies a link to the game you're in, such as
  `https://isnotnullable.github.io/quake2-modern/join/#203.0.113.5:27910`.
  When you host, the address is the one your router opened (or
  `cl_discord_address`); single player, demos and LAN-only addresses are refused.
* The page offers "Open in Q2 Modern", the Windows download, and
  `connect <address>` for the console.
* "Open in Q2 Modern" uses the `q2modern://` link the game registers for you
  on Windows and Linux (`cl_links 1`, the default; 0 removes it). If the game
  is already running, that copy joins.
* On first run the game looks for Quake 2's `baseq2/pak0.pak`: next to the
  game, then Steam's libraries, GOG and the usual folders. If it can't find
  it, it asks you to pick the folder. It remembers the folder; saves and
  settings stay next to Q2 Modern. `gamedata` shows the folder,
  `gamedata find` searches again at the next start. `+set basedir` or
  `+set cddir` skip the search.
* In Discord, the bot ([tools/discord-bot](../tools/discord-bot)) posts the
  same link: `/q2 invite address:<ip:port>`.

## Tools

| Tool | What it does |
|---|---|
| [tools/benchmark](../tools/benchmark) | One command times every renderer on the benchmark demos and writes a results file (no personal data). `-Upload` opens a pull request with it, and `charts.py` draws the charts in [MODERN_CHANGES.md](../MODERN_CHANGES.md#other-machines). |
| [tools/scenes](../tools/scenes) | Scripted, repeatable scenes (glass, water, under water, quad, damage, railgun, rocket) for comparing the renderers screenshot to screenshot. |
| [tools/regression](../tools/regression) | The full regression of a Windows build against another (made for the 64-bit move): the renderer suite with every frame's hash checked between the builds, timedemos, gamebench native and bridged, saves, and a smoke test of every renderer. [First run](../tools/regression/results/2026-12-19-2990wx.md): x64 against 32-bit on the owner's 2990WX. |
| [tools/rendertest](../tools/rendertest) | The renderer test suite: plays 20 demos frame-exactly in every renderer at 100 frames of game time a second and scores every frame's RGB difference between them (`capture`, `rtcompare`, `report.py`). |
| [tools/upscale-textures](../tools/upscale-textures) | Makes the AI-upscaled textures and menu art from your own pak files. |
| [tools/upscale-cinematics](../tools/upscale-cinematics) | Makes the AI-upscaled cinematics from your own original videos, with a settings window and side-by-side previews. |
| [tools/subtitles](../tools/subtitles) | Makes the subtitle files from your own game's sounds and videos with a local speech-to-text model. |
| [tools/mods](../tools/mods) | `hash_mod.py` checks a mod download and its backup copy and writes its entry into the mod list. |
| [tools/discord-mock](../tools/discord-mock) | A stand-in for the Discord app and tests of the engine's Discord code, run by CI. |
| [tools/discord-bot](../tools/discord-bot) | The public Discord bot (Cloudflare Workers): `/q2 invite address:<ip:port>` posts a join link, `/q2 get` the download. Its README has the deploy steps. |
| [tools/portmap-test](../tools/portmap-test) | Tests the router port opening against a pretend router (Linux), and against a real one from Windows. |

Test and benchmark helpers in the engine: `timedemo` with `bench_out`,
`bench_demo`, `bench_shots` and `bench_quit`; `test_background` keeps
automated runs from taking focus; the `setviewpos`, `viewpos`, `hurt`,
`wait N` and `waitready` commands drive the scripted scenes; `capture` (with the `capture_*` cvars) drives the renderer test suite. `capture`, its
cvars and the `bench_*` cvars are in local and CI builds only, not in
releases (see [Building](#building)), so the benchmark, the renderer suite
and the regression need one of those builds. Every new and
changed cvar and command is listed in
[MODERN_CHANGES.md: New and changed cvars](../MODERN_CHANGES.md#new-and-changed-cvars).

## Testing and CI

* CI (`.github/workflows/build.yml`) builds Windows with Visual Studio and
  MinGW (32-bit, plus the 64-bit build with bridge32, the release build) for every
  pull request and push to `main`, and a universal macOS build for pushes to
  `main`. The built files are under each run's Artifacts. The Discord tests
  ([tools/discord-mock](../tools/discord-mock)) run on every pull request
  and push, with AddressSanitizer and UBSan; they cover the invite links and
  the game-data search too. `pages.yml` publishes the invite page (`site/`)
  on pushes to `main`, and `release.yml`, run by hand, publishes the Windows
  zip the page links to.
* Windows is played on real hardware. Linux has been run-tested in a virtual
  display (Mesa). macOS builds in CI but hasn't been run on a
  real Mac.
* The renderers are compared with the scripted scenes and with timedemo
  screenshots at fixed frames (`bench_shots`), which show the same picture on
  every run and machine.
* The renderer test suite ([tools/rendertest](../tools/rendertest)) plays 20
  demos frame-exactly in software, OpenGL and Vulkan and compares every frame.
  On the owner's GTX 1080 Ti ([first full run](../tools/rendertest/results/2026-12-16-gtx1080ti/report.md))
  OpenGL and Vulkan match within 0.006 to 0.027 (mean RGB difference out of
  255). Software differed by 1.5 to 4.3 there, down from about 7 before it
  started lighting walls and models the way OpenGL does (`sw_lightcurve`);
  later changes took demo1 to 0.70 on the same PC, and the five long demos
  to 0.66 to 1.26 ([rerun](../tools/rendertest/results/2026-12-16-long-53d11b5/report.md)).
  Software gives the same pixels on Windows and Linux. The goal is exactly
  zero differing pixels, Vulkan against OpenGL and software against OpenGL
  (the next steps are open in PRs #93 and #94); every fix so far is listed under
  [Renderer fixes](../MODERN_CHANGES.md#renderer-fixes).

## Known limitations

The main ones: releases are Windows only (other builds come from CI),
releases r490, r496 and r513 let a server you join reach the test tools
(update to r527, the latest; r521 and later leave them out), the software renderer
is about 20% slower in the 64-bit build, bridged 32-bit mods cost more CPU
than native ones, there is no CD
audio or controller support yet, hosting for players outside your network
needs a router with UPnP or NAT-PMP on (or a hand-made port forward), and
macOS hasn't been run on a real Mac. The current list is kept in
[MODERN_CHANGES.md: Known limitations](../MODERN_CHANGES.md#known-limitations).
