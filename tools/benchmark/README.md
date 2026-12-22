# Benchmarks

One command runs every renderer (software, OpenGL, Vulkan) on the benchmark
demos and writes one results file for the machine, ready to commit.

## Running

It needs a build with the test tools (`bench_out`): your own build or the
zip from a CI run's Artifacts. Release zips leave them out, because a server
could reach them (see [Building](../../MODERN_CHANGES.md#building)).

Copy `benchmark.bat` and `benchmark.ps1` next to `quake2.exe` and run
`benchmark.bat` (double-click it, or `.\benchmark.bat` in PowerShell). To pick demos or renderers, run the script directly:

```powershell
powershell -ExecutionPolicy Bypass -File benchmark.ps1 -Demos demo1,stress -Renderers soft,gl
```

By default it runs `demo1`, plus `stress` when `baseq2\demos\stress.dm2` is
there (the 32-player `stress32` demo from the test scenes works well; copy
it to `baseq2\demos\stress.dm2`). Each run is a `timedemo` in a hidden window (`test_background 2`),
with vsync, the frame cap and sound off, at the resolution in your config.
Test runs never write `config.cfg`, and demos are played with `demomap`,
which leaves the save slots alone, so your settings and saves stay as they
were. Multiplayer demos play as timedemos too: the client no longer resets
`timedemo` to 0 on a multiplayer demo, which it did before as an anti-cheat
rule meant for servers. If any run gives no result, the script names it and exits with 1.

The results go to `benchmarks\<date>-<cpu>-<gpu>.json` next to the game. That
file holds:

- the system: CPU model and instruction sets (SSE2 to AVX-512, so a CPU
  without AVX2 such as Bulldozer shows as such), logical cores (all of them, and how many the
  32-bit game can use), RAM, OS
  version;
- for each run: date, build, demo, renderer, GPU and driver strings,
  resolution, the settings that matter for speed, frames, seconds, fps,
  median and 99th-percentile frame time, and every frame's time in ms,
  split into where it went: the 3D view (`render_ms`), putting the frame
  on screen (`present_ms`), and for the software renderer the part of the
  view its threads drew together (`jobs_ms`; `render_ms - jobs_ms` is what
  the main thread did alone).

It holds no user name, computer name, paths, serial numbers or addresses.

On other systems, any timedemo with `bench_out` set writes the same file:

```sh
./quake2 +set test_background 2 +set vid_ref gl +set bench_out bench.json \
    +set bench_demo demo1 +set bench_quit 1 +timedemo 1 +demomap demo1.dm2
```

`bench_shots 100,500,900` also saves a screenshot at those timedemo frames.
A timedemo draws every demo frame once, so frame 500 is the same picture on
every run and every machine: compare two builds' screenshots to check that a
speed change didn't change the image (add `+set con_notifytime 0` to hide
the message lines, which follow real time).

## Charts

Put results files in the repository's `benchmarks/` folder and run, from the
repository root:

```sh
python3 tools/benchmark/charts.py
```

It writes `docs/bench/fps-by-machine.svg` (each renderer's fps on each
machine), `docs/bench/index-<file>-<demo>.svg` (each frame's fps divided by
100 for every renderer, so 1.09 = 109 fps on one fixed scale), and the table between
the `bench:begin` and `bench:end` markers in `MODERN_CHANGES.md`. It needs
only Python 3's standard library.

`python3 tools/benchmark/thread_sweep.py <results folder>` draws the software
renderer's thread-scaling chart (`docs/bench/sw-thread-scaling.svg` and
`.csv`) from a sweep's `sweep-<setup>-<mode>-run<n>.json` files: setups
8c8t to 32c64t, modes a (8-bit), b (true colour), c (true colour + AI
textures).

## Uploading results

`benchmark.ps1 -Upload` (or `benchmark.bat -Upload`) opens a pull request
that adds the results file to `benchmarks/`; it never pushes to `main`. It
needs a GitHub token, set up once:

1. On GitHub: Settings → Developer settings → Personal access tokens →
   Fine-grained tokens → Generate new token.
   - Repository access: *Only select repositories* → `quake2-modern`.
   - Permissions: *Contents* read and write, *Pull requests* read and write.
   - Pick an expiry; nothing else is needed.
2. In PowerShell, store it in your user environment without it showing on
   screen or in the command history:

   ```powershell
   $t = Read-Host 'Paste the token' -AsSecureString
   [Environment]::SetEnvironmentVariable('Q2_BENCH_TOKEN',
       [Net.NetworkCredential]::new('', $t).Password, 'User')
   ```

   Open a new window afterwards so it is picked up. To remove it later:
   `[Environment]::SetEnvironmentVariable('Q2_BENCH_TOKEN', $null, 'User')`.

If the GitHub CLI (`gh`) is installed and signed in, the script uses it
instead and no token needs setting up.

The token is only read from that variable (or from `gh`). It is never put on
a command line, written to a file or into the results, and the script never
asks for a password.
