# Renderer test suite: the five long demos again, GTX 1080 Ti, 2026-12-16

The five longest demos of the [first full run](../2026-12-16-gtx1080ti/report.md)
again on the owner's PC (Threadripper 2990WX, GTX 1080 Ti, Windows), with
`main` at `53d11b5`: PR #85's Vulkan fix plus PRs #77 to #79, at 100 frames
of game time a second, 1280x720, `sw_texfilter 1`.

## What it shows

* **Vulkan draws every frame.** On q2dm1_4v4_va_vga, q2dm7_4v4_niedobitki
  and q2dm8_4v4_va_vga all three renderers ran to the end of the demo
  (102,411, 120,281 and 95,771 frames, up to 33 minutes of game time). The
  first run's Vulkan captures stopped near 95,000 frames, and the other two
  stopped with them.
* **Software crashed on two demos**: on q2dm3_thresh_immortal at frame
  37,644, and on q2dm7_b100d_skyline at frame 71,466, so those two are
  incomplete (the frames all three drew are compared). On
  q2dm3_thresh_immortal, and on stress32_q2dm1 in a later run, it was the
  Windows build's software renderer reading below a model's skin
  (`R_AliasSpans_S`), which came in with PR #79 and was fixed in
  [PR #89](https://github.com/isnotnullable/quake2-modern/pull/89). With
  that fix, both run past where they crashed on the PC. q2dm7_b100d_skyline
  is still to be rerun on the PC with the fix; in the cloud it now plays
  past 93,000 frames.
* **OpenGL vs Vulkan: 0.009 to 0.011** on all five, as before.
* **Software vs OpenGL: 0.66 to 1.26**, down from 1.57 to 2.05 in the first
  run (PRs #77 to #79).
* **Software on Windows vs Linux**: with PRs #86 and #89, the PC's and the
  cloud's software frames are identical. That covers every frame of demo1
  (6,881) and stress32_q2dm1 (17,831), and the first 30,000 of
  q2dm3_thresh_immortal. This needs the same game data on both: the PC's
  `baseq2/players` (player models and skins, not in `pak0.pak`) was
  missing in the cloud at first, and that alone made multiplayer frames
  differ.

![Mean RGB difference per demo](overview.svg)

Mean difference: the average over every pixel and channel of |a - b|, 0 to 255. Visible: the share of pixels where some channel differs by more than 16 levels. p99: 99% of frames differ less than this. Identical: frames whose pixels match exactly.

## Software vs OpenGL

| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |
|---|---:|---:|---:|---:|---:|---|
| q2dm1_4v4_va_vga | 102411 | 0 (0.0%) | 1.26 | 1.58% | 4.79 | 9582 (40.76) |
| q2dm3_thresh_immortal (incomplete) | 37741 | 0 (0.0%) | 0.71 | 1.40% | 3.36 | 7704 (29.51) |
| q2dm7_b100d_skyline (incomplete) | 71482 | 0 (0.0%) | 0.78 | 1.61% | 3.66 | 2211 (42.32) |
| q2dm7_4v4_niedobitki | 120281 | 0 (0.0%) | 0.95 | 1.97% | 4.90 | 104800 (47.41) |
| q2dm8_4v4_va_vga | 95771 | 0 (0.0%) | 0.66 | 0.51% | 3.56 | 9310 (39.66) |

## Software vs Vulkan

| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |
|---|---:|---:|---:|---:|---:|---|
| q2dm1_4v4_va_vga | 102411 | 0 (0.0%) | 1.26 | 1.58% | 4.80 | 9582 (40.93) |
| q2dm3_thresh_immortal (incomplete) | 37741 | 0 (0.0%) | 0.71 | 1.41% | 3.37 | 7704 (29.51) |
| q2dm7_b100d_skyline (incomplete) | 71482 | 0 (0.0%) | 0.78 | 1.61% | 3.66 | 2211 (42.48) |
| q2dm7_4v4_niedobitki | 120281 | 0 (0.0%) | 0.95 | 1.97% | 4.90 | 104800 (47.54) |
| q2dm8_4v4_va_vga | 95771 | 0 (0.0%) | 0.66 | 0.51% | 3.57 | 9310 (39.86) |

## OpenGL vs Vulkan

| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |
|---|---:|---:|---:|---:|---:|---|
| q2dm1_4v4_va_vga | 102411 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 69210 (0.67) |
| q2dm3_thresh_immortal (incomplete) | 37741 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 15441 (0.42) |
| q2dm7_b100d_skyline (incomplete) | 71482 | 0 (0.0%) | 0.01 | 0.02% | 0.08 | 2210 (0.70) |
| q2dm7_4v4_niedobitki | 120281 | 0 (0.0%) | 0.01 | 0.03% | 0.10 | 87210 (0.89) |
| q2dm8_4v4_va_vga | 95771 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 9310 (0.68) |

## Per demo

![q2dm1_4v4_va_vga](q2dm1_4v4_va_vga-diff.svg)

![q2dm3_thresh_immortal](q2dm3_thresh_immortal-diff.svg)

![q2dm7_b100d_skyline](q2dm7_b100d_skyline-diff.svg)

![q2dm7_4v4_niedobitki](q2dm7_4v4_niedobitki-diff.svg)

![q2dm8_4v4_va_vga](q2dm8_4v4_va_vga-diff.svg)
