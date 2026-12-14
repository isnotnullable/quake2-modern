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
8. [Vulkan renderer](#vulkan-renderer)
9. [Cinematics](#cinematics)
10. [AI-upscaled textures](#ai-upscaled-textures)
11. [Sound](#sound)
12. [Input and modern defaults](#input-and-modern-defaults)
13. [New and changed cvars](#new-and-changed-cvars)
14. [Open pull requests](#open-pull-requests)
15. [Known limitations](#known-limitations)
16. [History](#history)
17. [Changelog](#changelog)

## Roadmap at a glance

[ROADMAP.md](ROADMAP.md) is the source of truth: it has the status of each item,
the software renderer benchmarks, and is updated by every pull request that
changes an item's state. In short:

* **Done:** crash, sound and menu fixes; sharp UI scaling; widescreen and
  borderless display; modern defaults; SDL3 platform layer with 64-bit
  macOS/Linux and CI; HD and AI-upscaled cinematics; sound output device
  selection and Enter on the quit screen; id's 3.21 base; a true-colour,
  GL-like, multithreaded software renderer with a built-in profiler
  ([PR #3](https://github.com/isnotnullable/quake2-modern/pull/3)); safe
  renderer switching in a game; faster true-colour particles and HUD, and no
  more sprites hidden behind translucent edges (PRs #14, #15); optional
  AI-upscaled textures and a 16:9 console background (OpenGL, PRs #6, #19,
  #21, #22, #24); unlit true-colour glass (PR #23); CI fixes (PR #17);
  background test runs (PR #20); a Vulkan renderer that looks the same as
  OpenGL (PR #13).
* **In progress:** uncapped frame rate with one
  vsync setting and an fps counter (PR #8); console background back to the
  GPU version (PR #25); AI-upscaled textures for the software
  renderer; AI texture seam fixes; full settings menus.
* **Planned, in order:** rendering first (water reflections in every renderer; a SIMD pass on the software renderer),
  then multiplayer (mod installer, invite links, server browser, Discord Rich
  Presence, bots), controller support with no extra aim assist, first-run
  setup with a "Pure Q2" / "Modern" preset, quality of life (quicksave
  slots, subtitles, colorblind HUD, an objective compass for single player
  and co-op, off by default), macOS build. Every item must pass the scope
  rule: no gameplay changes, no scope creep. Backlog: a 64-bit Windows build
  that runs 32-bit mods through bridge32, a separate x86 emulator library,
  and a native-resolution generative cinematic upscale.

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
  for every pull request and every push to `main`, and a universal macOS
  binary for pushes to `main` and on demand (Actions > build > Run workflow).
  The built files are under each run's Artifacts. A newer push cancels the
  older run of the same branch or PR, and the macOS upload is retried once if
  GitHub's artifact service times out.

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
* **Crash on thin sprites and beams at the view edge** (for example
  hyperblaster bolts): a polygon whose right edge clamped to no rows at all
  made `R_PolygonDrawSpans` walk past the end of its span list. It now
  returns early.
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

### Texture filter: true colour, like GL (sw_texfilter 1)

`sw_texfilter 1` ("texture filter" in Options > Video, software) makes the
software renderer's 3D view look like the OpenGL renderer. It is off by
default; 0 is the classic 8-bit look, and `sw_texfilter 2` keeps the older
ordered-dither smoothing. The HUD, console and menus stay pixel-sharp 8-bit in
every mode.

What it changes:

* **World:** coloured RGB lightmaps and coloured dynamic lights, bilinear
  filtered textures, the same brightness as the 8-bit renderer (the curve is
  measured from `colormap.pcx`).
* **Models and the view weapon:** bilinear skins, smooth light that takes the
  colour of the light around them; translucent models and quad/pent shells
  blend with their real alpha.
* **Sprites, beams, particles:** explosions, flares and beams are filtered;
  particles are round, soft-edged dots like GL's. As in GL, particles and
  translucent models don't write depth, so their transparent edges never hide
  sprites or particles behind them.
* **Water, lava, slime, windows:** filtered and, where translucent, blended in
  32 bits. Glass is drawn at the texture's own brightness (unlit), as in GL,
  so its pattern and what's behind it show through.
* **Sky:** uses GL's 24-bit `env/*.tga` when it is there instead of the
  posterized `.pcx`.
* **Screen tints** (quad, damage, pickups, underwater) cover the 3D view only,
  as in GL.
* **Screenshots** (`screenshot`, F12) save the true-colour frame as
  `quake_YYYYMMDD_HHMMSS_N.tga`, written in the background.

Not covered: stippled translucency (`sw_stipplealpha 1`) and the underwater
warp fall back to 8-bit. The surface cache grows from 12 to 40 bytes per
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
[ROADMAP.md](ROADMAP.md#software-renderer-performance).

| cvar | default | meaning |
|---|---|---|
| `sw_threads` | 0 | render threads: 0 = every logical CPU (up to 32), 1 = single-threaded, N = N |
| `sw_threadaffinity` | 0 | where the threads run (Windows 10+): 0 auto (every CPU of the fastest class, so Intel E-cores are left out), 1 unpinned, 2 one L3 group (CCX/CCD), 3 one NUMA node, 4 physical cores pinned, 5 all logical CPUs pinned |
| `sw_maincore` | -1 | the main thread's core (Windows 10+): -1 auto (fastest core, render threads kept off it), -2 not pinned, N = logical CPU N |

The chosen layout is printed to the console (`cpu topology:`,
`software renderer:`, `main thread:`).

What runs in parallel, each thread taking bands of screen rows: world
surface spans and z, surface cache texel fills, opaque models (replayed per
triangle in the original order, so the z-buffer sees the same writes),
true-colour particles (they don't write z, so each band draws its rows of
every dot in order), and the present. Still serial: edge sorting, triangle
setup, 8-bit particles, translucent surfaces, the 2D interface (whose scaled
blits copy repeated rows instead of redrawing them). The topology comes from GetSystemCpuSetInformation
(cores, L3 group, NUMA node, efficiency and scheduling class) and the L3 sizes
from GetLogicalProcessorInformationEx, so new CPUs need no table. `sw_maincore
-1` times the top-ranked physical cores once (about 0.1 s) and pins the main
thread (game, client, sound and its share of drawing) to the fastest; on the
2990WX that gained about 4%.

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
  Video > driver, or `vid_ref vk`. It needs a Vulkan 1.1 driver (GeForce 600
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
* `gl_swapinterval` works as in OpenGL: 1 is vsync (FIFO), 0 is uncapped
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
  ~1,300 draws (merged into ~150 batches) is 0.6 ms.
* The AI-upscaled texture options (`r_upscaled`, `r_upscaled_pics`, PR #6)
  work in Vulkan too: it builds `ref_shared/r_upscaled.c` and loads textures
  through the same `gl_image.c`, and the options are on the same video menu
  page.
* Fix (OpenGL and Vulkan): `vid_fullscreen 0` at startup came up as
  exclusive fullscreen, because the "no display mode changes on this
  driver" check ran before the driver was known and flipped 0 to 1. Only
  exclusive fullscreen (1) is checked now.
* The Vulkan C headers are in `third_party/vulkan`; the driver is loaded at
  run time through SDL, so no SDK is needed to build. Shaders are in
  `ref_vk/shaders` with their SPIR-V committed; `compile.sh` rebuilds it.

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
  Theora/Vorbis via ffmpeg).
  They are generated on your own PC and never stored in this repository.

If the chosen version is missing (the id logo has no HD version, for example),
the classic `.cin` plays. HD/AI videos keep their own aspect, are timed by the
frame numbers in their Ogg granule positions (encoders, the remaster's included,
leave out unchanged frames, and the previous picture stays up for them), are drawn in true colour by both renderers, and their audio is resampled
for the mixer (switched to 44 kHz while they play). The GL cinematic texture is
re-created after `vid_restart`.

## AI-upscaled textures

Two options in the OpenGL video menu, both off ("original") by default:

* **world graphics** (`r_upscaled 1`): wall textures, skies, model and player
  skins, sprites.
* **menu and HUD art** (`r_upscaled_pics 1`): menu, HUD and console pics,
  hybrid: the AI paints the background, but text, digits and outlines, and
  anything the AI changed, are drawn from the original with the pixel-exact
  Scale4x, so letters are never misspelt or smeared. Small or dim lettering
  is found by its cluster of fainter steps and drawn the same way. On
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
flag). The engine keeps every texture's original size for texture
coordinates and layout, so only the sharpness changes. GL textures may now be
up to 4096 pixels (or the card's limit) instead of 256. Changing an option
restarts the renderer. The loader (`ref_shared/r_upscaled.c`, PNG via
`stb_image`) is shared so the software and Vulkan renderers can use the same
files; they don't yet.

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
| `sw_texfilter` | 0 | software: 1 = true-colour, GL-like look; 2 = ordered-dither smoothing |
| `sw_threads` | 0 | software: render threads; 0 = every logical CPU (up to 32), 1 = single-threaded |
| `sw_threadaffinity` | 0 | software: CPU placement, 0 auto ... 5 (see [Multithreading](#multithreading-sw_threads-sw_threadaffinity-sw_maincore)) |
| `sw_maincore` | -1 | software: main thread core; -1 auto (fastest), -2 not pinned, N = logical CPU |
| `sw_profile_auto` | 0 | software: N-second profile when a map starts (not saved) |
| `cl_horplus` | 1 | Hor+ field of view on widescreen |
| `scr_uiscale` | 0 | UI scale; 0 = automatic, 1 = original size, N = N times |
| `cin_mode` | 0 | 0 classic, 1 HD remaster, 2 AI upscaled |
| `cin_hdpath` | "" | folder of the remaster's `.ogv` files (overrides the Steam search) |
| `cin_keepaspect` | 1 | cinematics keep their aspect ratio |
| `cin_smooth` | 1 | bilinear cinematic scaling |
| `cin_blend` | 1 | cross-fade cinematic frames |
| `r_upscaled` | 0 | OpenGL and Vulkan: 1 = AI-upscaled world textures, skins, sprites, skies |
| `r_upscaled_pics` | 0 | OpenGL and Vulkan: 1 = AI-upscaled menu, HUD and console pics |
| `vid_ref` | soft | renderer: `soft`, `gl` or `vk` (Vulkan) |
| `vk_device` | -1 | Vulkan: GPU number from the console list; -1 prefers a discrete GPU |
| `vk_validation` | 0 | Vulkan: Khronos validation layer, needs the Vulkan SDK (not saved) |
| `vk_speeds` | 0 | Vulkan: frame timing breakdown every 200 frames (not saved) |
| `s_khz` | 11 | 44 and 48 now work |
| `s_debug` | 0 | mixer diagnostics once a second (not saved) |
| `s_device` | "" | sound output device name; "" = system default |
| `test_label` | "" | for automated test runs: draws the text and the renderer in the top-right corner on every frame (not saved) |
| `test_background` | 0 | for automated test runs, command line only (not saved): 1 = borderless window at `vid_xpos`,`vid_ypos` that never takes focus, is never raised and never grabs the mouse; 2 = the same but hidden (timedemos) |

Commands: `moderndefaults` (apply the modern defaults again), `s_devices` (list sound output devices), `sw_profile [seconds]` (software renderer profile to `swprof.txt`).

## Open pull requests

These are not on `main` yet. Each pull request updates this file and
[ROADMAP.md](ROADMAP.md) when it merges.

### PR #25: console background back to GPU sampling

PR #24 sampled the 16:9 console background's AI-painted sides on the CPU to
avoid a Windows GPU driver timeout, but the result was almost black at the
sides with a hard seam. This puts the outpaint back to the PR #6 version that
produced the kept background, and documents the timeout risk.

### PR #8: uncapped frame rate

Frames are drawn at `vid_maxfps` (-1 = monitor refresh, the default; 0 = no
limit; N = custom) while moves still go to the server at id's `cl_maxfps`, so
movement and strafe-jumping are unchanged (`cl_async 1`; 0 restores id's
loop, and timedemos always use it). `vid_vsync` (0 off, 1 on, 2 adaptive)
replaces `sw_vsync` and `gl_swapinterval`. `scr_showfps 1` shows an fps counter.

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

- **`pending`** · 2026-12-14 · isnotnullable (Opus 5.5) · merge of PR #13
  Vulkan renderer `ref_vk` (Vulkan 1.1, Pascal GPUs and newer): OpenGL's scene
  code on a Vulkan back end, so it looks and works the same as OpenGL;
  "Vulkan" in the video menu, falls back to OpenGL without a Vulkan driver.
  - `pending` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `ab809d0` isnotnullable (Opus 5.5): Docs: the Vulkan renderer is merged
  - `b593e8f` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `0d35188` isnotnullable (Opus 5.5): Merge main into vulkan-renderer
  - `d25d5f5` isnotnullable (Opus 5.5): ref_vk: don't recreate the swapchain every frame while minimized
  - `a5a8a34` isnotnullable (Opus 5.5): ref_vk: vk_speeds timing; fix vid_fullscreen 0 at startup
  - `0625462` isnotnullable (Opus 5.5): ref_vk: uncapped frame rate with gl_swapinterval 0
  - `4f1cb9e` isnotnullable (Opus 5.5): Docs: Vulkan renderer test results
  - `e666b67` isnotnullable (Opus 5.5): Docs: the Vulkan renderer is PR #13
  - `f6af53d` isnotnullable (Opus 5.5): Add a Vulkan renderer (ref_vk)
- **`2e941bb`** · 2026-12-14 · isnotnullable (Opus 5.5)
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
  single long GPU steps tripped Windows' driver timeout.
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
