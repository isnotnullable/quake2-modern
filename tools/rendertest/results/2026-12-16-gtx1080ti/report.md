# Renderer test suite: GTX 1080 Ti, 2026-12-16

The full suite on the owner's PC (Threadripper 2990WX, GTX 1080 Ti, Windows):
20 demos, software, OpenGL and Vulkan side by side at 100 frames of game time
a second, 1280x720, `sw_texfilter 1`, compared frame by frame by `rtcompare`.
1,028,021 frames compared per pair of renderers (about 2.9 hours of game time).

Build: `main` at `ee1777b` (PR #66 with PRs #72 and #74, the first two
`sw_lightcurve` steps). It came before PRs #77 to #79, which take software
against OpenGL on demo1 from 2.54 to about 0.73 in the cloud.

## What it shows

* **OpenGL vs Vulkan: 0.006 to 0.027** mean RGB difference out of 255, and 0.02%
  to 0.07% of pixels visibly different, on every demo. No frame is identical.
* **Software vs OpenGL or Vulkan: 1.51 to 4.30** (0.59% to 10.2% of pixels
  visibly different). It was 7.02 on demo1 before PRs #72 and #74 (13.6%
  visible). Single-player maps differ most (sp_space 4.30), and the 4v4
  and duel demos least.
* **Vulkan stops early on the five longest demos.** On q2dm1_4v4_va_vga,
  q2dm3_thresh_immortal, q2dm7_b100d_skyline, q2dm7_4v4_niedobitki and
  q2dm8_4v4_va_vga (about 95,000 frames and more), Vulkan's capture ends 39 to
  118 frames before the other two. Its `frames.csv` is cut off in the middle of
  a line, so the process ended abruptly. Those demos are marked incomplete; the
  frames all three drew are compared. Fixed in PR #85: the
  [rerun of the five](../2026-12-16-long-53d11b5/report.md) has Vulkan
  drawing every frame.
* **q2dm2_naymlis_randy**: on the demo's very last frame the three renderers
  are at different game times (rtcompare stops there), an edge case at the
  end of the demo.
* **Software on this PC vs software in the cloud** (Linux x86-64, the same
  source): 89% of demo1's frames, 86% of demo2's, 25% of stress32_q2dm1's and
  82% of the first 14,135 of q2dm1_fuse_orzo's give the same hash. Every SIMD
  level (`sw_simd` 0 to 3) gives the same hashes on one machine, and 1 and 4
  threads do too, so the rest comes from the platforms: the 32-bit Windows
  build against the 64-bit Linux one (C library maths, compiler output).
  Fixed in PRs #86 and #89: every frame is now identical (see the
  [rerun](../2026-12-16-long-53d11b5/report.md)). Part of the multiplayer
  difference was game data: the cloud lacked `baseq2/players`.

![Mean RGB difference per demo](overview.svg)

Mean difference: the average over every pixel and channel of |a - b|, 0 to 255. Visible: the share of pixels where some channel differs by more than 16 levels. p99: 99% of frames differ less than this. Identical: frames whose pixels match exactly.

## Software vs OpenGL

| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |
|---|---:|---:|---:|---:|---:|---|
| demo1 | 6881 | 0 (0.0%) | 2.54 | 3.45% | 5.29 | 6459 (11.14) |
| demo2 | 6171 | 0 (0.0%) | 2.40 | 4.46% | 6.05 | 5764 (30.50) |
| stress32_q2dm1 | 17831 | 0 (0.0%) | 3.12 | 5.33% | 5.87 | 2352 (15.24) |
| q2dm1_fuse_orzo | 60711 | 0 (0.0%) | 1.66 | 0.86% | 4.44 | 57581 (43.17) |
| q2dm1_4v4_va_vga (incomplete) | 95644 | 0 (0.0%) | 2.00 | 1.70% | 5.50 | 9582 (41.47) |
| q2dm2_naymlis_randy (incomplete) | 72731 | 0 (0.0%) | 1.80 | 0.89% | 5.40 | 58430 (38.90) |
| q2dm2_epoch_redeye | 61291 | 0 (0.0%) | 1.83 | 0.90% | 5.79 | 54260 (42.60) |
| q2dm3_luci_epoch_1 | 66121 | 0 (0.0%) | 2.15 | 4.38% | 6.58 | 3739 (32.04) |
| q2dm3_luci_epoch_2 | 65131 | 0 (0.0%) | 2.23 | 4.51% | 6.99 | 50800 (30.16) |
| q2dm3_thresh_immortal (incomplete) | 98873 | 0 (0.0%) | 2.05 | 4.07% | 5.96 | 7704 (32.37) |
| q2dm7_evilpope_raija | 61661 | 0 (0.0%) | 1.51 | 1.84% | 4.23 | 50070 (40.08) |
| q2dm7_b100d_skyline (incomplete) | 96764 | 0 (0.0%) | 1.57 | 1.71% | 4.52 | 2211 (42.83) |
| q2dm7_4v4_niedobitki (incomplete) | 95980 | 0 (0.0%) | 1.71 | 2.01% | 5.22 | 14740 (46.62) |
| q2dm8_vga_vl_nybar | 93441 | 0 (0.0%) | 1.63 | 0.59% | 4.62 | 65200 (40.19) |
| q2dm8_4v4_va_vga (incomplete) | 95535 | 0 (0.0%) | 1.64 | 0.60% | 4.57 | 9310 (40.40) |
| sp_base1 | 6651 | 0 (0.0%) | 2.87 | 4.47% | 9.65 | 4410 (18.04) |
| sp_mine1 | 6651 | 0 (0.0%) | 2.76 | 4.53% | 8.47 | 3344 (13.94) |
| sp_power1 | 6651 | 0 (0.0%) | 2.91 | 5.21% | 9.20 | 4389 (13.32) |
| sp_city1 | 6651 | 0 (0.0%) | 2.61 | 3.69% | 8.72 | 3204 (16.15) |
| sp_space | 6651 | 0 (0.0%) | 4.30 | 10.22% | 12.70 | 4360 (17.35) |

## Software vs Vulkan

| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |
|---|---:|---:|---:|---:|---:|---|
| demo1 | 6881 | 0 (0.0%) | 2.54 | 3.45% | 5.29 | 6459 (11.14) |
| demo2 | 6171 | 0 (0.0%) | 2.40 | 4.46% | 6.06 | 5764 (30.51) |
| stress32_q2dm1 | 17831 | 0 (0.0%) | 3.12 | 5.31% | 5.87 | 2352 (15.27) |
| q2dm1_fuse_orzo | 60711 | 0 (0.0%) | 1.66 | 0.86% | 4.45 | 57581 (43.33) |
| q2dm1_4v4_va_vga (incomplete) | 95644 | 0 (0.0%) | 2.00 | 1.70% | 5.51 | 9582 (41.65) |
| q2dm2_naymlis_randy (incomplete) | 72731 | 0 (0.0%) | 1.80 | 0.89% | 5.40 | 58430 (39.06) |
| q2dm2_epoch_redeye | 61291 | 0 (0.0%) | 1.83 | 0.91% | 5.80 | 54260 (42.77) |
| q2dm3_luci_epoch_1 | 66121 | 0 (0.0%) | 2.15 | 4.38% | 6.59 | 3739 (32.05) |
| q2dm3_luci_epoch_2 | 65131 | 0 (0.0%) | 2.23 | 4.51% | 7.00 | 50800 (30.34) |
| q2dm3_thresh_immortal (incomplete) | 98873 | 0 (0.0%) | 2.05 | 4.07% | 5.96 | 7704 (32.37) |
| q2dm7_evilpope_raija | 61661 | 0 (0.0%) | 1.51 | 1.84% | 4.23 | 50070 (40.21) |
| q2dm7_b100d_skyline (incomplete) | 96764 | 0 (0.0%) | 1.58 | 1.71% | 4.53 | 2211 (42.99) |
| q2dm7_4v4_niedobitki (incomplete) | 95980 | 0 (0.0%) | 1.71 | 2.02% | 5.23 | 14740 (46.78) |
| q2dm8_vga_vl_nybar | 93441 | 0 (0.0%) | 1.63 | 0.59% | 4.63 | 65200 (40.36) |
| q2dm8_4v4_va_vga (incomplete) | 95535 | 0 (0.0%) | 1.64 | 0.60% | 4.57 | 9310 (40.60) |
| sp_base1 | 6651 | 0 (0.0%) | 2.87 | 4.48% | 9.66 | 4410 (18.09) |
| sp_mine1 | 6651 | 0 (0.0%) | 2.76 | 4.54% | 8.48 | 3344 (13.94) |
| sp_power1 | 6651 | 0 (0.0%) | 2.91 | 5.22% | 9.21 | 4389 (13.35) |
| sp_city1 | 6651 | 0 (0.0%) | 2.61 | 3.69% | 8.74 | 3204 (16.16) |
| sp_space | 6651 | 0 (0.0%) | 4.31 | 10.23% | 12.70 | 4360 (17.35) |

## OpenGL vs Vulkan

| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |
|---|---:|---:|---:|---:|---:|---|
| demo1 | 6881 | 0 (0.0%) | 0.01 | 0.03% | 0.07 | 3601 (0.11) |
| demo2 | 6171 | 0 (0.0%) | 0.02 | 0.05% | 0.10 | 2252 (0.14) |
| stress32_q2dm1 | 17831 | 0 (0.0%) | 0.03 | 0.07% | 0.12 | 287 (1.79) |
| q2dm1_fuse_orzo | 60711 | 0 (0.0%) | 0.01 | 0.02% | 0.09 | 57581 (0.72) |
| q2dm1_4v4_va_vga (incomplete) | 95644 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 69210 (0.67) |
| q2dm2_naymlis_randy (incomplete) | 72731 | 0 (0.0%) | 0.01 | 0.02% | 0.09 | 69708 (0.96) |
| q2dm2_epoch_redeye | 61291 | 0 (0.0%) | 0.01 | 0.02% | 0.11 | 1230 (0.69) |
| q2dm3_luci_epoch_1 | 66121 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 23162 (0.56) |
| q2dm3_luci_epoch_2 | 65131 | 0 (0.0%) | 0.01 | 0.03% | 0.11 | 45812 (0.52) |
| q2dm3_thresh_immortal (incomplete) | 98873 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 40172 (2.36) |
| q2dm7_evilpope_raija | 61661 | 0 (0.0%) | 0.01 | 0.02% | 0.08 | 129 (0.96) |
| q2dm7_b100d_skyline (incomplete) | 96764 | 0 (0.0%) | 0.01 | 0.02% | 0.08 | 2210 (0.70) |
| q2dm7_4v4_niedobitki (incomplete) | 95980 | 0 (0.0%) | 0.01 | 0.03% | 0.09 | 87210 (0.89) |
| q2dm8_vga_vl_nybar | 93441 | 0 (0.0%) | 0.01 | 0.02% | 0.11 | 71613 (0.88) |
| q2dm8_4v4_va_vga (incomplete) | 95535 | 0 (0.0%) | 0.01 | 0.02% | 0.10 | 9310 (0.68) |
| sp_base1 | 6651 | 0 (0.0%) | 0.02 | 0.04% | 0.10 | 4402 (0.15) |
| sp_mine1 | 6651 | 0 (0.0%) | 0.01 | 0.04% | 0.12 | 5542 (0.14) |
| sp_power1 | 6651 | 0 (0.0%) | 0.02 | 0.04% | 0.12 | 2323 (0.17) |
| sp_city1 | 6651 | 0 (0.0%) | 0.01 | 0.04% | 0.09 | 6062 (0.14) |
| sp_space | 6651 | 0 (0.0%) | 0.02 | 0.04% | 0.10 | 5511 (0.35) |

## Per demo

![demo1](demo1-diff.svg)

![demo2](demo2-diff.svg)

![stress32_q2dm1](stress32_q2dm1-diff.svg)

![q2dm1_fuse_orzo](q2dm1_fuse_orzo-diff.svg)

![q2dm1_4v4_va_vga](q2dm1_4v4_va_vga-diff.svg)

![q2dm2_naymlis_randy](q2dm2_naymlis_randy-diff.svg)

![q2dm2_epoch_redeye](q2dm2_epoch_redeye-diff.svg)

![q2dm3_luci_epoch_1](q2dm3_luci_epoch_1-diff.svg)

![q2dm3_luci_epoch_2](q2dm3_luci_epoch_2-diff.svg)

![q2dm3_thresh_immortal](q2dm3_thresh_immortal-diff.svg)

![q2dm7_evilpope_raija](q2dm7_evilpope_raija-diff.svg)

![q2dm7_b100d_skyline](q2dm7_b100d_skyline-diff.svg)

![q2dm7_4v4_niedobitki](q2dm7_4v4_niedobitki-diff.svg)

![q2dm8_vga_vl_nybar](q2dm8_vga_vl_nybar-diff.svg)

![q2dm8_4v4_va_vga](q2dm8_4v4_va_vga-diff.svg)

![sp_base1](sp_base1-diff.svg)

![sp_mine1](sp_mine1-diff.svg)

![sp_power1](sp_power1-diff.svg)

![sp_city1](sp_city1-diff.svg)

![sp_space](sp_space-diff.svg)
