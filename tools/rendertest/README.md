# Render tests

Tools for comparing the three renderers (software, OpenGL, Vulkan) frame by
frame on recorded demos, and for making busy stress-test demos. Test tooling
only: nothing here ships with the game, and no demos or game data are stored
in this repository. Bring your own `pak0.pak`/`pak1.pak` and put the demos in
`baseq2/demos/`.

## Deterministic captures (`test_shots`)

The engine has a test mode for this (see `client/cl_main.c`):

    quake2 +set test_shots 30 +set test_shotname rt +set vid_ref gl +demomap foo.dm2

* Every frame steps the clocks by exactly 10 ms (game, client and the
  real-time clock used by console text), whatever the wall clock does, so
  every run sees the same frames. (`fixedtime` can't be used: demos reset it.)
* The client's random numbers are reseeded from the client clock on every
  frame, so particles come out the same in every renderer.
* A screenshot `scrnshot/rt_0030.tga` is taken at the first server frame at
  or after every 30 seconds of demo time, exactly on the server frame (no
  interpolation), and the game quits when the demo ends (also when it ends
  with a map change, which would otherwise make the demo play again).
* Only those frames are drawn (`test_skipdraw 1`, the default); the client
  still runs every frame, so trails and particles are the same as when every
  frame is drawn. A 20-minute demo takes about two minutes.
* The player's `config.cfg` is never written while `test_shots` is set.
* `screenshot <name>` writes `scrnshot/<name>.tga` (or `.pcx` in the 8-bit
  software renderer) in all three renderers.

Two runs of the same renderer give bit-identical screenshots (checked for
all three renderers on Mesa, on demos and on maps).

OpenGL test shots are read just before the frame is swapped: after the swap
the back buffer is undefined, and with page flipping (NVIDIA on Windows) it
holds the previous drawn frame, one interval early. Compare shots made on the
same platform: Windows' and Linux's C libraries give different random numbers,
so particles land differently between the two.

## Scripts

| Script | What it does |
|---|---|
| `run.sh <game dir> <out dir> <soft\|gl\|vk> <demo>...` | plays each demo with `test_shots`, collects `<out>/<demo>/<ref>_<sec>.png`; headless with `xvfb-run` when there is no display; `RT_INTERVAL`, `RT_WIDTH`, `RT_HEIGHT`, `RT_ARGS`, `RT_TIMEOUT` change the defaults (30 s, 1920×1080, none, 1800 s) |
| `run.ps1` | the same on Windows (PowerShell), hidden (`test_background 2`) so the PC stays usable; game data read from the install through `cddir`, nothing written there; shots stay TGA |
| `compare.py <dir> <ref a> <ref b>` | per-frame mean absolute difference, share of pixels off by more than 24 levels, and SSIM, worst first; writes a CSV |
| `sheet.py <dir> <sec> <out.png> <ref>...` | side-by-side sheet of one frame with a difference map; `--crop x,y,w,h` to zoom |
| `golden.sh <game dir> <out dir> [map...]` | CI golden images: 4 shots, 2 s apart, of each map (default base1 to base3, the free demo's maps) in all three renderers at 1280×720 |
| `check.py <shots> --baseline <dir> [--report <dir>]` | fails when a renderer drifts from its baseline (SSIM < 0.995 or mean difference > 0.5) or OpenGL and Vulkan differ (SSIM < 0.97); reports software against OpenGL; `--report` writes sheets of failing frames |
| `fakebots.py` | a crowd of scripted network players for stress-test demos (below) |

On a map instead of a demo (`+map base1`), set `test_shotcount` too: a map
has no end. Map runs are deterministic, monsters included.

The `rendertest` GitHub workflow runs `golden.sh` and `check.py` on every pull
request against the shots of the last successful run on `main`, with Mesa's
llvmpipe (OpenGL) and lavapipe (Vulkan) under Xvfb and id's free demo data
downloaded at run time.

Software runs with `sw_texfilter 1` (the true-colour, GL-like look), which is
the look it is meant to match.

## Stress-test demos (`fakebots.py`)

    quake2 +set dedicated 1 +set deathmatch 1 +set maxclients 72 +set cheats 1 \
        +set timelimit 0 +set fraglimit 0 +map q2dm1 &
    python3 tools/rendertest/fakebots.py --bots 32 --seconds 180 --record stress32.dm2

`fakebots.py` connects N fake players (plain protocol 34 clients, stock game
DLL; `cheats 1` is for `give all` and the camera's `god`/`noclip`). Each one
picks another player, turns to face it and runs at it firing rockets, rails,
grenades, BFG, hyperblaster and chaingun, and turns away when it gets stuck.
One more client, the camera, records the match: it flies (god mode, noclip)
only to spots where players have recently stood, a few hundred units from the
biggest crowd, and looks at it. The recording is a normal demo for `demomap`
and `timedemo`.

Protocol 34 limits a frame to 1,400 bytes. At 32 players the camera loses no
frames; at 48 about a third, and at 64 about half, of the frames don't fit and are lost
(written as empty frames, so the demo still plays at the right speed).
