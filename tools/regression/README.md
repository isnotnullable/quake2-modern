# Full regression (Windows)

`run-regression.ps1` runs every check the project has on a Windows build
against a reference build, and writes one summary. It was made for the move
to 64-bit: the 64-bit build under test (`x64\`) against the 32-bit build of
the same commit (`x86\`), but any two builds work.

```powershell
powershell -ExecutionPolicy Bypass -File run-regression.ps1 -GameDir G:\Games\quake2
powershell -ExecutionPolicy Bypass -File run-regression.ps1 -GameDir G:\Games\quake2 -Steps smoke,saves,gamebench
```

`GameDir` holds `baseq2\pak*.pak` (and `baseq2\players`); nothing there is
written. `x64\` and `x86\` (or `-New` and `-Old`) are laid out like the
renderer suite's test folder: the build, `rtcompare.exe`, and the demos in
`baseq2\demos` (see [tools/rendertest](../rendertest/README.md)). Put
`run-suite.ps1` and `demos.txt` from `tools/rendertest` next to this script.
Both builds need the test tools (`capture`, `bench_out`): your own builds or
the zips from CI runs' Artifacts, not the release zip, which leaves them out
(see [Building](../../MODERN_CHANGES.md#building)).

| Step | What it checks |
|---|---|
| `smoke` | Each renderer (software, OpenGL, Vulkan) starts, loads base1 with sound on at volume 0 (every other run has sound off), takes a screenshot, plays the intro cinematic and quits with no error in its console log |
| `saves` | Save, load, and load again from another map; a save made by the other build is refused ("Savegame from an older version"), not loaded |
| `gamebench` | The game code on base1, base2 and jail1 for 1,000 frames, for id's game and the Modern game: New's native game, Old's `gamex86.dll` natively, and the same `gamex86.dll` through bridge32 in New. Bridged must match native 32-bit on every frame's world checksum; native 64-bit against 32-bit is reported |
| `bench` | `timedemo` of demo1 (and `stress` when `baseq2\demos\stress.dm2` is there) in every renderer, 3 runs, both builds |
| `suite` | The renderer test suite on New: every demo in `demos.txt`, software, OpenGL and Vulkan compared frame by frame |
| `hashes` | The same demos on Old, then every frame's pixel hash in every renderer, New against Old |

The results go to `results\` next to the script: a log and console log per
run, the gamebench and timedemo files, the two suite folders, and
`summary.txt`. The script exits with 1 if anything failed, and
`summary.txt` names it. `tools/rendertest/report.py results\suite-new
--hashes results\suite-old` makes the suite's report with the hash check.

## Results

| Run | Machine | Result |
|---|---|---|
| [2026-12-19](results/2026-12-19-2990wx.md) | 2990WX, GTX 1080 Ti, Windows; x64 against 32-bit | Software and Vulkan pixel-identical on every frame of 20 demos, OpenGL within one colour level, game code identical; three 64-bit bugs found and fixed; software 20% slower on x64 |
