# Renderer test suite

Plays the same demos in the software, OpenGL and Vulkan renderers at a fixed
100 frames of game time a second, whatever speed each renderer really runs
at, and compares every frame of every renderer pixel by pixel. The result is
a per-frame score a person can read (the mean RGB difference, 0 to 255, and
the share of visibly different pixels), the worst frames side by side with
their RGB difference, a review video and charts.

## How it works

* **`capture <demo> [<out prefix>]`** (engine command, `client/cl_capture.c`)
  plays the demo with every frame stepping game time by exactly
  1000/`capture_fps` ms (10 ms at the default 100 fps). Every frame is drawn,
  read back (`re.ReadFrame`: software from its composed frame, OpenGL from
  the back buffer before the swap, Vulkan from its scene image) and hashed.
  The client's effects (particles, trails, explosions) take their random
  numbers from a private generator that the capture seeds, and the screen's
  clock (console lines, blinking) follows the game time too, so frame N is
  the same moment, with the same particles, in every renderer and on every
  run. Frames before the demo starts (loading, connecting) aren't captured.
* **`rtcompare`** (built next to `quake2`) listens on a local TCP port; each
  renderer's `capture` sends its frames there (`capture_send
  127.0.0.1:<port>`), and it compares them in lock step, so nothing has to be
  stored: 20 full demos at 100 fps are about 1.3 million frames per
  renderer. It stops with an error if the streams are ever not at the same
  game time.
* **`run-suite.ps1`** (Windows) and **`run-suite.sh`** (Linux, headless,
  Mesa for OpenGL and Vulkan) run every demo in `demos.txt` in all three
  renderers at once, at 1280x720.
* **`report.py`** turns a results folder into `report.md`, `overview.svg`
  and a chart per demo, and with `--hashes <other results>` checks every
  renderer's frame hashes against another run or another machine.

## Running it

The build must have the test tools (`capture`): your own build or the zip
from a CI run's Artifacts. Release zips leave them out, because a server
could reach them (see [Building](../../MODERN_CHANGES.md#building)).

Windows (TestDir holds the build: `quake2.exe`, `ref_*.dll`, `SDL3.dll`,
`rtcompare.exe`, `baseq2\game.dll`, and the demos in `baseq2\demos`; the
pak files are read from GameDir):

    .\run-suite.ps1 -GameDir G:\Games\quake2 -Ffmpeg C:\ffmpeg\bin\ffmpeg.exe
    .\run-suite.ps1 -GameDir G:\Games\quake2 -Demos demo1,sp_base1 -Renderers soft,gl

Linux:

    tools/rendertest/run-suite.sh <game dir> <out dir> [soft,gl,vk] [demos...]
    python3 tools/rendertest/report.py <out dir> [--hashes <other out dir>]

ffmpeg is needed only for the review video and the worst-frame pictures;
without it the CSV, JSON and frame hashes are still written. With one
renderer (`soft` alone) the run only writes the frame hashes.

Comparing frame hashes between machines needs the same game data on both,
including any loose files next to the paks: `baseq2/players` (player models
and skins) is not in `pak0.pak` on every install, and without it the
multiplayer demos draw differently.

By hand, in one renderer: `quake2 +set capture_quit 1 +capture demo1.dm2
out/demo1_soft` writes `out/demo1_soft.frames.csv`.

## Output, per demo

| file | what |
|---|---|
| `<demo>.csv` | one line per frame: game time, server frame, every renderer's pixel hash, and per pair of renderers the mean RGB difference (overall and per channel, 0-255), the share of pixels that differ at all, visibly (> 16 levels in a channel) and strongly (> 64), and the largest difference |
| `<demo>.json` | summary per pair: identical frames, mean difference, visibly different pixels, the 50th/95th/99th percentile frame, the worst frames |
| `<demo>-worst-<a>_<b>-<frame>.png` | the worst frames of a pair at full size: the two renderers and their RGB difference |
| `<demo>.mp4` | every 4th frame (so it plays at the game's speed): the renderers on top, the RGB difference of each pair below, with the frame's scores |
| `<demo>_<renderer>.frames.csv` | the renderer's own frame hashes |

The RGB difference pictures show `|a - b|` per channel, times 4: black is
identical, and the colour says which channel differs (red: only the red
channel, white: all three).

## The demos

`demos.txt` lists the 20: id's demo1 and demo2, the benchmark's 32-player
stress demo, twelve multiplayer matches (1v1 and 4v4 on q2dm1, 2, 3, 7 and
8; public recordings, not stored here, identified by md5), and five
scripted single-player demos (base1, mine1, power1 under water, city1,
space) that fire every weapon at the monsters. `record-sp.sh` makes those
from your own game files with `sp-body1.cfg` and `sp-body2.cfg`.

## Results

| Run | Machine | Software vs OpenGL | OpenGL vs Vulkan |
|---|---|---|---|
| [2026-12-16, long demos](results/2026-12-16-long-53d11b5/report.md) | 2990WX, GTX 1080 Ti, Windows; `main` at `53d11b5`, the five longest demos | 0.66 to 1.26 mean | 0.009 to 0.011 mean |
| [2026-12-16](results/2026-12-16-gtx1080ti/report.md) | 2990WX, GTX 1080 Ti, Windows; `main` at `ee1777b` | 1.51 to 4.30 mean (demo1 2.54; 7.02 before `sw_lightcurve`) | 0.006 to 0.027 mean |

Numbers are the mean RGB difference out of 255 over every frame of a demo.
The report has every demo and pair, the frame-by-frame charts and the known
issues found (Vulkan's capture ending early on the longest demos, software
hashes that differ between Windows and Linux builds). Both have been fixed since:
Vulkan in [PR #85](https://github.com/isnotnullable/quake2-modern/pull/85)
and the software hashes in
[PR #86](https://github.com/isnotnullable/quake2-modern/pull/86) (with
[PR #89](https://github.com/isnotnullable/quake2-modern/pull/89), a crash the
long-demo rerun found); every fix
the suite has led to is listed under
[Renderer fixes](../../MODERN_CHANGES.md#renderer-fixes).

## Cvars

| cvar | default | meaning |
|---|---|---|
| `capture_fps` | 100 | frames of game time a second (a divisor of 1000) |
| `capture_send` | "" | host:port of `rtcompare` |
| `capture_cmd` | "" | a command to pipe the raw RGB frames into (an encoder such as ffmpeg; `%w %h %r %o` = width, height, fps, out prefix) |
| `capture_frames` | 0 | stop after this many frames (0: the whole demo) |
| `capture_quit` | 0 | 1 = quit when the capture ends, also when an error ends it (a missing demo or map) |
| `capture_seed` | 1 | seed of the effects' random numbers |
