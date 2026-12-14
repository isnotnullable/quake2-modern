# Quake 2 (3.21): modern display and software renderer update

This tree is id Software's 3.21 GPL release, with changes for windowed (borderless)
fullscreen, widescreen modes with Hor+ field of view, and a speed-up pass on the
software renderer (`ref_soft`). The Windows (Win32) port gets all of it. The
Linux/X11/SVGALib backends were not changed, but the Hor+ FOV and the renderer
speed-ups are in shared code.

## Building

A CMake build replaces the Visual C++ 6 `.dsw`/`.dsp` files. Current Visual
Studio versions can no longer open those. The old files are still in the tree.

Visual Studio 2019/2022 (it must be 32-bit, so use `-A Win32`):

    cmake -S . -B build -A Win32
    cmake --build build --config Release

MinGW-w64, cross-compiling from Linux (this is how the tree was verified):

    cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake
    cmake --build build -j

MSYS2 (mingw32 shell): `cmake -S . -B build -G Ninja && cmake --build build`

The build produces `quake2.exe`, `ref_soft.dll`, `ref_gl.dll` and `gamex86.dll`.
Put `gamex86.dll` in `baseq2/` and the other files next to the `baseq2` folder of
an installed copy of the game (you need the original `pak0.pak`).

Notes:
* The build defines `C_ONLY`, so the portable C rasterizers are used instead of
  the 1997 MASM/inline-asm routines. MinGW cannot build that asm, and it has fixed
  limits for the old resolutions. The performance work below targets the C code.
* The game is still 32-bit only. A 64-bit port is a separate, larger job.
* Small fixes were needed for modern compilers: forward slashes in four
  `#include` paths, and conflicting prototypes in `g_items.c`, `gl_local.h`,
  `snd_win.c` and `sys_win.c`.

## Borderless windowed fullscreen

`vid_fullscreen` now takes three values:

| value | meaning |
|---|---|
| 0 | windowed (as before) |
| 1 | exclusive fullscreen (as before; changes the display mode, DirectDraw in software) |
| 2 | **borderless**: an undecorated window that covers the monitor, with no mode change and instant alt-tab |

* The video menu's "fullscreen" option now cycles through windowed, exclusive and borderless.
* Alt+Enter switches between windowed and the last fullscreen style you used
  (borderless by default).
* Borderless uses the monitor the window was last on (`vid_xpos`/`vid_ypos`), so
  you can drag the window to a second screen and then switch.
* **Software renderer:** the game renders at `sw_mode` and the frame is scaled to the
  monitor with nearest-neighbour filtering. `sw_keepaspect 1` (the default) adds
  letterbox or pillarbox bars. `sw_keepaspect 0` stretches the frame to fill the screen.
  For example, `sw_mode 12` (960x540) on a 1080p screen scales by exactly 2x.
* **OpenGL renderer:** borderless always renders at the monitor's native resolution
  (it ignores `gl_mode`).
* When the window loses focus, it only minimizes in exclusive mode.
* The exe is now DPI-aware (per-monitor v2 where available). Without that, Windows
  display scaling (125%, 150%...) misreports the desktop size and blurs the window.

## Widescreen

New entries in the mode list (`sw_mode` / `gl_mode`, and the video menu). Modes 0 to 9
are unchanged, so existing configs still work.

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

**Hor+ field of view** (`cl_horplus 1`, the default): `fov` is treated as the
horizontal FOV of a 4:3 view. On a wider screen the vertical FOV stays the same as
on 4:3 and the horizontal FOV grows to fit, so you see more at the sides instead of
less at the top and bottom. 4:3 and narrower screens are unchanged.
`cl_horplus 0` restores the original behaviour.

The software renderer's resolution limit went from 1600x1200 to 5120x2880. The
underwater warp, which overflowed its tables above 1280 pixels wide, now works at
any resolution (see below).

## Software renderer performance pass

Measured with a micro-benchmark of the affected routines. It used the original and
new C code, built as 32-bit with gcc -O2 and run on a 2.3 GHz Xeon, filling a
1920x1080 frame. These are the C paths; the 1997 asm is not used in this build.

| routine | before | after | |
|---|---|---|---|
| `D_DrawSpans16` (all textured world surfaces) | 3.68 ms | 2.25 ms | -39% (x87 to SSE2 math, then subdivision by 16 and locals) |
| `D_DrawTurbulent8Span` (water/slime/lava) | 5.14 ms | 2.77 ms | -46%, identical output |
| `R_DrawSurfaceBlock8_mip0` (surface cache build) | 1.62 ms | 1.54 ms | -5%, identical output |

What changed:

1. **SSE2 math for the MinGW build** (`-msse2 -mfpmath=sse`; 32-bit MSVC already
   defaults to SSE2). With x87 code, each `(int)float` cast reloads the FPU control
   word twice, and the span drawers do several of those per span.
2. **`D_DrawSpans16` really subdivides by 16.** The C version did one perspective
   divide every 8 pixels despite its name. The original x86 asm divided every 16, so
   this matches how the shipped Windows build looked, with half the divides.
3. **Inner loops run on local variables.** The span, turbulence, surface-block and
   alias-model loops stepped globals, or re-read `vid.colormap` and the step values,
   for every pixel. Every byte store can alias a global, so the compiler had to
   reload them each time. `R_PolysetDrawSpans8_Opaque` also tested the IR-goggles
   flag for every pixel.
4. **Bigger surface cache**: 12 bytes per pixel instead of 3, about 25 MB at 1080p.
   The 1997 size was set for 8 MB PCs. At HD resolutions it thrashes and keeps
   re-lighting surfaces. `sw_surfcacheoverride` still overrides it.
5. **New present path**: the 8-bit frame is expanded to a 32-bit DIB through a
   256-entry table (about 0.9 ms at 1080p in the same benchmark), then blitted or
   stretched. GDI no longer does a colour-table conversion on every blit, palette
   flashes cost nothing, and borderless scaling works.
6. **Underwater warp at full resolution.** The view was rendered into a fixed
   320x240 buffer and scaled up. The view is now rendered at full resolution, and the
   wave period and amplitude scale with the screen height, so it looks the same as
   before but sharp. This costs one extra full-screen pass underwater. It also fixes
   out-of-bounds reads in the old tables at widths above 1280.

## Not done / follow-ups

* Not run-tested: the tree compiles and links, but it has not been run against game
  data in this environment.
* The 2D HUD, console and menus still draw at 1:1 pixel size, so they are small at
  1080p and above. Scaling them is the natural next step.
* The weapon model uses the same (wider) FOV as the view under Hor+, so it looks a
  little smaller on 21:9.
* The Linux backends (`linux/`) do not have borderless mode or the new mode list.

## Round 2 (overnight fixes and additions)

### Fixes
* **Software renderer crash at 2048 px and wider** (for example New Game at 2560x1440).
  Edge x positions used 12.20 fixed point, which overflows at x = 2048, and the game
  crashed in `R_StepActiveU` on the first frame. They now use 16.16. Two more limits
  were raised in the same pass: the span buffer (3000, which a 3440-wide view
  overruns) and the particle size shift (it went negative above about 2400 px).
* **Missing menu sounds.** On modern Windows, DirectSound's reported play position
  can step back slightly. The mixer took that as a whole buffer wrap and jumped
  ahead, so short sounds like the menu click were lost. A small backward step is
  now ignored.

### Cinematics
* Shown at the correct aspect ratio (pillarboxed), not stretched (`cin_keepaspect 1`).
* Smooth bilinear upscaling to the output resolution (`cin_smooth 1`, 0 = original
  sharp pixels). Software does it in true colour when it presents the frame. OpenGL
  now uploads the full 320-wide frame instead of squeezing it into 256 pixels.
* Cross-fades consecutive frames, which softens the 14 fps judder (`cin_blend 1`).
* The source videos are still 320x240. Really sharper intros need replacement
  video, see below.

### High-resolution UI
* Menus, HUD, console, centre prints and the inventory are scaled by an integer
  factor of screen height / 480 (1080p = 2x, 1440p = 3x, 2160p = 4x), using
  nearest-neighbour scaling of the original art, so it stays pixel-sharp and keeps
  its look. `scr_uiscale N` forces a scale (1 = original); 0 = automatic.
* OpenGL 2D art is no longer resampled to power-of-two sizes or bilinear-filtered,
  so it is sharp at every scale.

### Modern defaults
Applied once on top of an existing config, and on fresh installs. After that it is
all normal binds and cvars, so the menus and config can change it. To apply it again,
type `moderndefaults` in the console.
* WASD movement, Space jumps, Ctrl or C crouches, Shift walks
* Mouse 1 fires, Mouse 2 jumps, the mouse wheel switches weapons, E uses an item, Q is next item
* Mouselook on (`freelook 1`), `lookspring 0`, `lookstrafe 0`, mouse not inverted, `m_filter 0`
* Always run (`cl_run 1`), crosshair on, `fov 90` with Hor+
* Video defaults: borderless fullscreen (`vid_fullscreen 2`) at desktop resolution (mode 25)

### Optional software texture smoothing
`sw_texfilter 1` gives world textures in the software renderer an ordered-dither
"bilinear" look, similar to Unreal's software renderer. Each pixel samples the
texture at a sub-texel offset from a 2x2 screen pattern. Up close, hard texel edges
turn into a fine dither. It is off by default, and in the benchmark it roughly
doubles the cost of world texturing (about +2 ms at 1080p).

### HD and AI-upscaled cinematics
Options > cinematics picks which version of each cinematic plays (`cin_mode`):

* **classic** (0, default): the original 320x240 14 fps `.cin` files, as before.
* **HD remaster** (1): the 2023 remaster's 1080p Ogg Theora videos, played straight
  from your own Steam install (`rerelease\baseq2\video\*.ogv`, found through the
  registry and Steam's library list; set `cin_hdpath` to the folder to override), or
  from `baseq2\video\hd\<name>.ogv`. Nothing is copied or changed.
* **AI upscaled** (2): `baseq2\video\ai\<name>.ogv`, made only from the original
  `.cin` files with `tools/upscale-cinematics` (Real-ESRGAN plus RIFE frame
  interpolation). These are generated locally and are never part of this repository.

If the chosen version is missing (the id logo has no HD version, for example) the
classic `.cin` plays. HD/AI videos keep their own aspect (16:9 for the remaster),
are drawn in true colour by both renderers (the software renderer presents them
through the same true-colour path as the classic cinematics, and maps them to the
game palette for screenshots), and their audio is resampled for the mixer, which is
switched to 44 kHz while they play.

The decoders are Xiph's libogg, libtheora and libvorbis (BSD licensed, GPL
compatible), decoder parts only, in `third_party/` with their licences.

## v6: sound after cinematics

The v3 DirectSound jitter fix kept its cursor history across sound restarts.
The intro cinematic restarts sound (s_khz 22 and then back), so after it the
stale cursor could pin the mixer clock and all sound stopped (attract demo,
menus). The history is now reset in S_Init, discarded when it does not fit the
current buffer, and only backward steps under 1024 samples count as jitter.

## v7: sw_texfilter from cfg files, menu option

sw_texfilter is now registered before default.cfg/config.cfg/autoexec.cfg run.
Before, a plain `sw_texfilter 1` line in a cfg was dropped as an unknown
command, because the ref DLL that creates the cvar loads later. It is also
in Options > Video > software as "texture filter".

## v8: the real cause of missing sound

id's portable C mixer for 8-bit samples (client/snd_mix.c,
S_PaintChannelFrom8) indexed the volume table with `leftvol >> 11`. With
volumes clamped to 0..255 that is always 0, so every sound effect mixed as
silence whenever s_loadas8bit was 1 (the default). The 1997 exe used the x86
asm version, which was correct; this build is C only (no MASM), so the bug
showed up. The index is now `>> 3`. Cinematic audio uses a separate raw path,
which is why the intro was audible. Diagnostics: `s_debug 1` prints the
mixer state once a second.

## SDL3 platform layer (Windows, macOS, Linux)

The Win32 window, DirectDraw, DirectSound and WGL code is replaced by one
platform layer on SDL3 (`sdl/`). The game, renderers and every fix above are
unchanged; only the layer under them moved. The old `win32/` window, input
and sound files are still in the tree but no longer built.

| file | job |
|---|---|
| `sdl/sys_sdl.c` | `main()`, main loop, errors, dedicated console, game library loading |
| `sdl/vid_sdl.c` | loads `ref_soft` / `ref_gl`, mode list, Alt+Enter, window position |
| `sdl/in_sdl.c` | event pump, keyboard, mouse |
| `sdl/snd_sdl.c` | sound output |
| `sdl/rw_sdl.c` | software renderer window and present path |
| `sdl/glimp_sdl.c`, `sdl/qgl_sdl.c` | OpenGL window, context and function pointers |
| `sdl/q_shunix.c` | memory, time and file helpers for macOS/Linux (`win32/q_shwin.c` on Windows) |

What stays the same:
* `vid_fullscreen` 0 / 1 / 2 (windowed / exclusive / borderless), Alt+Enter,
  the mode list including 25 (desktop) and -1 (custom), `vid_xpos`/`vid_ypos`
  choosing the monitor.
* Software renderer: the 8-bit frame is expanded through the palette and
  scaled to the window with nearest-neighbour filtering, so it stays
  pixel-sharp; `sw_keepaspect` bars. The GPU now does the scaling.
  Cinematics are still blended and bilinear-scaled in true colour.
* OpenGL in borderless renders at the monitor's native resolution.
* Sound: id's mixer with the v6 and v8 fixes; SDL plays the ring buffer.
  The game still goes quiet when it is in the background, as before.

What is different:
* Keys are read by physical position (scancode), like id's Win32 table, so
  the console key is the one under Esc on any keyboard layout.
* The mouse uses raw relative motion (no Windows pointer acceleration).
  Mouse buttons 4 and 5 can now be bound (`MOUSE4`, `MOUSE5`).
* New cvar `sw_vsync` (0 by default): vsync for the software renderer's
  present. GL keeps `gl_swapinterval`.
* `s_khz 44` now really gives 44.1 kHz (id's code fell back to 11 kHz);
  `s_khz 48` is accepted too. The default is still 11.
* CD audio is not supported (the cd commands are accepted and ignored).
  Joysticks are not read yet; controller support comes next.
* `gl_driver` is ignored; SDL loads the system OpenGL library.
* Windows needs `SDL3.dll` next to `quake2.exe` (the build copies it there).

### 64-bit

Windows stays 32-bit and keeps `gamex86.dll`, so existing mods still load.
macOS and Linux build 64-bit (`game.dylib` / `game.so`), which needed fixes:
`offsetof` instead of pointer-to-int casts for the save-game field tables
and the server's entity links, a 32-bit MD4 word, a vertex stride in the
software renderer's transparent-surface code that used `sizeof(pointer)`,
and signed z-buffer offsets.

### Building

    # Windows, Visual Studio (32-bit). Get SDL3-devel-<ver>-VC.zip from
    # https://github.com/libsdl-org/SDL/releases and unpack it.
    cmake -S . -B build -A Win32 -DSDL3_DIR=C:/path/SDL3-<ver>/cmake
    cmake --build build --config Release

    # Windows from Linux with MinGW-w64 (SDL3-devel-<ver>-mingw.tar.gz)
    cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake \
          -DSDL3_DIR=/path/SDL3-<ver>/i686-w64-mingw32/lib/cmake/SDL3
    cmake --build build

    # macOS (brew install sdl3) or Linux with SDL3 installed
    cmake -S . -B build && cmake --build build

Everything lands in `build/release/` laid out like an install: copy the
files next to your `baseq2` folder (the game library goes into `baseq2/`).

CI (`.github/workflows/build.yml`) builds Windows (Visual Studio and MinGW)
and a universal macOS binary on every push. The macOS build is untested on
real hardware. The Linux build was run-tested in a virtual display with the
software and OpenGL renderers (Mesa), including a map, transparent surfaces,
a cinematic and sound output.
