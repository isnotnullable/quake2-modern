# Quake 2 (3.21) modern: what changed

This tree is id Software's 3.21 GPL source release with a modern platform
layer (SDL3: Windows, macOS, Linux), widescreen and borderless display,
high-resolution UI, a faster software renderer, sound fixes, and optional
HD/AI-upscaled cinematics. The original look, feel and gameplay are kept: every
new behaviour that changes how the game looks or plays is an option, and the
classic behaviour is still available.

This file describes what is on `main`. Work that is still in an open pull
request is summarised under [Open pull requests](#open-pull-requests).

* [README.md](README.md): what this is, game data, licence.
* [ROADMAP.md](ROADMAP.md): what's done, in progress and planned (kept current).

## Contents

1. [Roadmap at a glance](#roadmap-at-a-glance)
2. [Building](#building)
3. [Base version: 3.21](#base-version-321)
4. [Platforms and 64-bit](#platforms-and-64-bit)
5. [Display](#display)
6. [High-resolution UI](#high-resolution-ui)
7. [Software renderer](#software-renderer)
8. [Cinematics](#cinematics)
9. [AI-upscaled textures](#ai-upscaled-textures)
10. [Sound](#sound)
11. [Input and modern defaults](#input-and-modern-defaults)
12. [New and changed cvars](#new-and-changed-cvars)
13. [Open pull requests](#open-pull-requests)
14. [Known limitations](#known-limitations)
15. [History](#history)
16. [Changelog](#changelog)

## Roadmap at a glance

[ROADMAP.md](ROADMAP.md) is the source of truth: it has the status of each item,
the software renderer benchmarks, and is updated by every pull request that
changes an item's state. In short:

* **Done:** crash, sound and menu fixes; sharp UI scaling; widescreen and
  borderless display; modern defaults; SDL3 platform layer with 64-bit
  macOS/Linux and CI; HD and AI-upscaled cinematics; sound output device
  selection and Enter on the quit screen; optional AI-upscaled
  textures (OpenGL).
* **In progress:** true-colour, multithreaded software renderer with a
  built-in profiler ([PR #3](https://github.com/isnotnullable/quake2-modern/pull/3));
  full settings menus.
* **Planned, in order:** Vulkan renderer (Pascal-compatible), multiplayer (mod
  installer, invite links, server browser, Discord Rich Presence, bots),
  controller support with no extra aim assist, first-run setup, quality of
  life (uncapped framerate, quicksave slots, subtitles, colorblind HUD),
  macOS build.
* **Backlog:** modern water reflections in every renderer.

## Building

CMake builds everything. The Visual C++ 6 `.dsw`/`.dsp` files are still in the
tree but are not maintained.

    # Windows, Visual Studio 2019/2022 (32-bit). Get SDL3-devel-<ver>-VC.zip from
    # https://github.com/libsdl-org/SDL/releases and unpack it.
    cmake -S . -B build -A Win32 -DSDL3_DIR=C:/path/SDL3-<ver>/cmake
    cmake --build build --config Release

    # Windows from Linux with MinGW-w64 (SDL3-devel-<ver>-mingw.tar.gz)
    cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake \
          -DSDL3_DIR=/path/SDL3-<ver>/i686-w64-mingw32/lib/cmake/SDL3
    cmake --build build

    # macOS (brew install sdl3) or Linux with SDL3 installed
    cmake -S . -B build && cmake --build build

Everything lands in `build/release/`, laid out like an install. Copy the files
next to the `baseq2` folder of your own copy of the game (the game library goes
into `baseq2/`). On Windows, `SDL3.dll` is copied next to `quake2.exe`.

Notes:

* The build defines `C_ONLY`: the portable C rasterizers are used instead of
  the 1997 MASM/inline asm. All performance work targets the C code.
* MinGW builds use SSE2 math (`-msse2 -mfpmath=sse`); 32-bit MSVC already does.
* The Ogg/Theora/Vorbis decoders for HD cinematics are built from
  `third_party/` (Xiph, BSD licensed, decoder parts only, licences included).
* CI (`.github/workflows/build.yml`) builds Windows (Visual Studio and MinGW)
  and a universal macOS binary on every push.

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
| `sdl/vid_sdl.c` | loads `ref_soft` / `ref_gl`, mode list, Alt+Enter, window position |
| `sdl/in_sdl.c` | event pump, keyboard, mouse |
| `sdl/snd_sdl.c` | sound output |
| `sdl/rw_sdl.c` | software renderer window and present path |
| `sdl/glimp_sdl.c`, `sdl/qgl_sdl.c` | OpenGL window, context and function pointers |
| `sdl/q_shunix.c` | memory, time and file helpers for macOS/Linux (`win32/q_shwin.c` on Windows) |

* **Windows** stays 32-bit and keeps `gamex86.dll`, so existing mods still load.
* **macOS and Linux** build 64-bit (`game.dylib` / `game.so`). That needed
  `offsetof` instead of pointer-to-int casts in the save-game field tables and
  the server's entity links, a 32-bit MD4 word, a fixed vertex stride in the
  software renderer's transparent-surface code, and signed z-buffer offsets.
* Small fixes for modern compilers: forward slashes in `#include` paths, and
  conflicting prototypes in `g_items.c`, `gl_local.h`, `snd_win.c` and `sys_win.c`.
* Testing: Windows is played on real hardware. Linux was run-tested in a
  virtual display with both renderers (Mesa), including a map, transparent
  surfaces, a cinematic and sound. macOS builds in CI but has not been run on
  real hardware.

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
  `sw_vsync 1` turns on vsync for the software present.
* **OpenGL renderer:** borderless always renders at the monitor's native
  resolution. Vsync is `gl_swapinterval`.
* The window only minimizes on focus loss in exclusive mode.
* The Windows build is DPI-aware, so display scaling (125%, 150%) does not blur
  the window or misreport the desktop size.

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

## Software renderer

### Crash fixes

* **Crash at 2048 px and wider** (for example New Game at 2560x1440): edge x
  positions used 12.20 fixed point, which overflows at x = 2048. They now use
  16.16. The span buffer (too small for 3440 wide) and the particle size shift
  (negative above about 2400 px) were fixed in the same pass.
* **Underwater warp** overflowed its tables above 1280 px wide. The view is now
  warped at full resolution, with wave period and amplitude scaled to the screen
  height, so it looks like the original but sharp.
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
[ROADMAP.md](ROADMAP.md#software-renderer-performance).

### Texture filter

`sw_texfilter 1` ("texture filter" in Options > Video > software) gives world
textures an ordered-dither "bilinear" look, like Unreal's software renderer. Off
by default; about +2 ms at 1080p. It is registered before the cfg files run, so
a `sw_texfilter 1` line in `autoexec.cfg` works.
[PR #3](#open-pull-requests) replaces this with a true-colour, GL-like look.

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
  (Real-ESRGAN plus RIFE frame interpolation, encoded with Xiph's encoder).
  They are generated on your own PC and never stored in this repository.

If the chosen version is missing (the id logo has no HD version, for example),
the classic `.cin` plays. HD/AI videos keep their own aspect, are timed by frame
number, are drawn in true colour by both renderers, and their audio is resampled
for the mixer (switched to 44 kHz while they play). The GL cinematic texture is
re-created after `vid_restart`.

## AI-upscaled textures

Two options in the OpenGL video menu, both off ("original") by default:

* **world graphics** (`r_upscaled 1`): wall textures, skies, model and player
  skins, sprites.
* **menu and HUD art** (`r_upscaled_pics 1`): menu, HUD and console pics. On
  screens wider than 4:3 the console background is a 16:9 version
  (`pics/conback_wide.png`) whose sides were painted by AI (Stable Diffusion
  1.5 inpainting) around the original, so it isn't stretched; with the option
  off the original stretched background is kept.

When an option is on, each texture of that kind is replaced by
`<mod>/upscaled/<original path>.png` if it exists (e.g.
`baseq2/upscaled/textures/e1u1/floor1_1.png`); anything without one keeps the
original. The replacements are made on your own PC from your own pak files only,
with [`tools/upscale-textures`](tools/upscale-textures) (`q2texprep`, built
with the game, plus Real-ESRGAN `realesrgan-x4plus` at 4x), and are never
stored in this repository. Tiling textures get a wrapped border while being
upscaled so they stay seamless, each keeps the original's average colour, and cut-outs keep the original's crisp
transparency. The engine keeps every texture's original size for texture
coordinates and layout, so only the sharpness changes. GL textures may now be
up to 4096 pixels (or the card's limit) instead of 256. Changing an option
restarts the renderer. The loader (`ref_shared/r_upscaled.c`, PNG via
`stb_image`) is shared so the software renderer can use the same files once
[PR #3](https://github.com/isnotnullable/quake2-modern/pull/3) is merged.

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

## New and changed cvars

All are saved to `config.cfg` unless noted.

| cvar | default | meaning |
|---|---|---|
| `vid_fullscreen` | 2 | 0 windowed, 1 exclusive, 2 borderless |
| `sw_mode` / `gl_mode` | 25 with modern defaults | modes 10 to 25 and -1 added (see [Widescreen modes](#widescreen-modes)) |
| `r_customwidth`, `r_customheight` | 1920, 1080 | size for mode -1 |
| `sw_keepaspect` | 1 | software: bars instead of stretching when scaling |
| `sw_vsync` | 0 | software: vsync on present |
| `sw_texfilter` | 0 | software: 1 = ordered-dither texture smoothing |
| `cl_horplus` | 1 | Hor+ field of view on widescreen |
| `scr_uiscale` | 0 | UI scale; 0 = automatic, 1 = original size, N = N times |
| `cin_mode` | 0 | 0 classic, 1 HD remaster, 2 AI upscaled |
| `cin_hdpath` | "" | folder of the remaster's `.ogv` files (overrides the Steam search) |
| `cin_keepaspect` | 1 | cinematics keep their aspect ratio |
| `cin_smooth` | 1 | bilinear cinematic scaling |
| `cin_blend` | 1 | cross-fade cinematic frames |
| `r_upscaled` | 0 | OpenGL: 1 = AI-upscaled world textures, skins, sprites, skies |
| `r_upscaled_pics` | 0 | OpenGL: 1 = AI-upscaled menu, HUD and console pics |
| `s_khz` | 11 | 44 and 48 now work |
| `s_debug` | 0 | mixer diagnostics once a second (not saved) |
| `s_device` | "" | sound output device name; "" = system default |

Commands: `moderndefaults` (apply the modern defaults again), `s_devices` (list sound output devices).

## Open pull requests

These are not on `main` yet. Each pull request updates this file and
[ROADMAP.md](ROADMAP.md) when it merges.

### PR #3: true-colour, multithreaded software renderer

[PR #3](https://github.com/isnotnullable/quake2-modern/pull/3)

* `sw_texfilter 1` becomes a true-colour, GL-like look: coloured RGB
  lightmaps, a 32-bit surface cache and bilinear filtering for the world, alias
  models and the view weapon, sprites, beams, water, sky, particles (round,
  soft dots) and translucency. The HUD and 2D stay pixel-sharp 8-bit.
  `sw_texfilter 2` keeps the ordered-dither look. Screenshots save the
  true-colour frame as `.tga`.
* Multithreaded rendering (`sw_threads`, 0 = every logical CPU up to 32,
  1 = single-threaded): world spans, surface caches, opaque models and the
  present run in parallel by screen-row bands.
* CPU-topology-aware thread placement (`sw_threadaffinity`, Windows 10+):
  reads cores, L3 groups (CCX/CCD), NUMA nodes and efficiency classes; auto
  uses every logical CPU of the fastest class (leaves out Intel E-cores).
* Main thread on the fastest core (`sw_maincore`, Windows 10+): -1 = auto
  (times the top-ranked cores once and picks the fastest), -2 = not pinned,
  N = logical CPU N.
* Built-in sampling profiler that needs no admin rights: `sw_profile [seconds]`
  writes `swprof.txt`; `+set sw_profile_auto N` starts one when a map loads.
* Fixes the thin strips at the screen edges with UI scaling in every renderer.

## Known limitations

* Windows builds are 32-bit only (for mod compatibility).
* The weapon model uses the wider Hor+ FOV, so it looks a little smaller on 21:9.
* No CD audio, no controller support yet.
* macOS is built in CI but untested on real hardware.
* The old `linux/` X11/SVGALib backends are not maintained; Linux uses SDL3.

## History

| build | change |
|---|---|
| v1 | CMake build, borderless fullscreen, widescreen modes, Hor+, software performance pass |
| v2 to v5 | 2048 px crash fix, menu sound fix, cinematic aspect and smoothing, sharp UI scaling, modern defaults, texture filter |
| v6 | sound kept working after cinematics (jitter history reset) |
| v7 | `sw_texfilter` works from cfg files; menu option |
| v8 | the real cause of missing sound: the C mixer's volume table index |
| PR #2 | SDL3 platform layer; 64-bit macOS/Linux; CI |
| PR #1 | HD remaster and AI-upscaled cinematics |
| PR #4 | sound output device selection; Enter confirms quit |
| PR #7 | id's 3.20 and 3.21 fixes; version string with build id |
| PR #5 | fix "Bad modeltype" after switching renderer mid-game |
| PR #9 | HD/AI cinematic timing with skipped frames |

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
#5, #7 and #9 were first made through GitHub, which stamped them in UTC−5;
they were re-authored in UTC with the same content.)

- **`pending`** · 2026-12-14 · isnotnullable (Opus 5.5) · merge of PR #6
  Optional AI-upscaled textures: two OpenGL video menu options (world
  graphics; menu and HUD art), off by default, using replacements made locally
  from the original paks with `tools/upscale-textures`, plus an AI-extended
  16:9 console background.
  - `pending` isnotnullable (Opus 5.5): upscale-textures.ps1: don't overwrite -Model with the SD model path
  - `931ff28` isnotnullable (Opus 5.5): Widescreen console background painted by AI (16:9)
  - `0dc3ba0` isnotnullable (Opus 5.5): q2texprep: keep each texture's average colour
  - `6ab14c0` isnotnullable (Opus 5.5): AI-upscaled textures: two video menu options and the upscale tool
- **`fd9fff4`** · 2026-12-14 20:55 · isnotnullable (Opus 5.5)
  History rewritten so the six PR merges made through GitHub are stamped in
  UTC and authored isnotnullable (Opus 5.5); code unchanged. Changelog
  hashes updated to the new history.
- **`6781930`** · 2026-12-14 20:52 · isnotnullable (Opus 5.5)
  Docs: changelog notes on merges; merges are now done locally in UTC.
- **`981775f`** · 2026-12-14 20:55 · isnotnullable (Opus 5.5)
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
