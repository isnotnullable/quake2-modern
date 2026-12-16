# AI-upscaled textures

Makes the textures for **Video > world graphics: AI upscaled** (`r_upscaled 1`) and
**Video > menu and HUD art: AI upscaled** (`r_upscaled_pics 1`; software renderer: in true colour) from the original game
files only. Both options are off by default; with them off, or for any texture that has
no upscaled version, the game uses the original pixel-sharp textures.

Pipeline: `q2texprep export` unpacks every wall texture (`.wal`), model and player skin,
sprite frame and sky from the pak files as a PNG (wall textures get a wrapped border so they
still tile without seams), Real-ESRGAN `realesrgan-x4plus` upscales them 4x, and
`q2texprep finish` crops the border, matches each texture's average colour to the original (Real-ESRGAN
comes out 10-15% darker), puts back the original transparency (so cut-outs stay
crisp) and writes `<mod>/upscaled/<original path>.png`, e.g.
`baseq2/upscaled/textures/e1u1/floor1_1.png`. The engine keeps each texture's original size
for texture coordinates and the HUD layout, so only the sharpness changes.

`q2texprep` is built with the game (`q2texprep.exe` next to `quake2.exe`).

Windows (any Vulkan GPU; downloads Real-ESRGAN on first run, or reuses the one in
`tools\upscale-cinematics\bin`):

```powershell
# a window with every option, Preview and Run full:
powershell -ExecutionPolicy Bypass -File tools\upscale-textures\upscale-textures.ps1 -Gui
# or straight from the command line:
powershell -ExecutionPolicy Bypass -File tools\upscale-textures\upscale-textures.ps1 -GameDir G:\Games\q2modern -Pics
```

**Options** (in the window, or on the command line):

| Option | Default | What it does |
|---|---|---|
| `-Model` | `realesrgan-x4plus` | The AI: Real-ESRGAN's `realesrgan-x4plus` (most texture detail), `realesrgan-x4plus-anime` (flat, clean shading) and `realesr-animevideov3` (softer, fast); the game-texture models `gtav-rgt-s`, `gtav-rgt-s-dither` and `texture-dat2` (below); or `lanczos` (no AI, smooth scaling only, for comparison). Each model's outputs are kept in the work folder, so switching back is quick. |
| `-ModelWorld`, `-ModelWeapons`, `-ModelCharacters`, `-ModelItems`, `-ModelPics` | `same` | A different model for walls, skies and sprites; weapons (view and world models, player weapons); players and monsters; other models; the menu, HUD and console art. `same` uses `-Model`. |
| `-Scale` | `4` | Size of the finished files: `4`, or `2` (a quarter of the memory, averaged down from the 4x result). |
| `-Sharpen` | `0` | Unsharp mask on the AI surface, 0–2. Lettering is never sharpened. |
| `-Grain` | `1` | Fine grain on walls and skins, 0–3 (`-NoGrain` = 0); see below. |
| `-Text` | `safe` | `safe`: menu text, the console font, signs and other lettering come from the original (see below); `ai`: AI everywhere, for comparison. |
| `-NoRestore` | off | Skips the contrast check that restores detail the AI smoothed away (see below). |
| `-ConsoleSize` | `desktop` | The console background at your primary monitor's height (rounded up to a whole multiple of the original's 240 lines, so 1440 at 1440p, 1200 at 1080p; Lanczos above the AI's 4x), `4x` (1280x960), or a height. Only above 960. |
| `-Pics`, `-NoWide` | | Also the menu, HUD and console art; skip the 16:9 console background. |

**Game-texture models**: Philip Hofmann's [4xTextures_GTAV_rgt-s](https://openmodeldb.info/models/4x-Textures-GTAV-rgt-s),
its [dither](https://openmodeldb.info/models/4x-Textures-GTAV-rgt-s-dither) variant (trained to
handle dithering, as in Quake II's palette art) and [4xTextureDAT2_otf](https://openmodeldb.info/models/4x-TextureDAT2-otf),
all trained on GTA V's textures (CC BY 4.0). On the preview samples they keep the originals'
colour speckle and shapes more faithfully than Real-ESRGAN, which invents bolder detail
(deeper floor grooves) and washes colour out. They are ONNX files, run by `q2onnx`
(`q2onnx.c`, plain C, built with the game's 64-bit builds: copy `q2onnx.exe` next to
`quake2.exe`) with ONNX Runtime on the GPU through DirectML. ONNX Runtime isn't linked: the
first use downloads Microsoft's DirectML build of it (25 MB, `onnxruntime.dll` and
`DirectML.dll`, checked by SHA-256; it is published as a package on pypi.org, but no Python is
used) into `bin\onnxruntime-<version>`, and the model into `bin\onnx`. Without `q2onnx.exe`
(32-bit builds) the tool falls back to `onnx-upscale.py`, which needs Python 3.9+. They are
transformer models, slower than Real-ESRGAN; `-Tile 128` if the GPU runs out of memory.

**Preview**: `-Preview` (or Preview in the window) makes only a handful of samples (four
walls, a crate, base1's sign, three skins, a menu item, the console font, the help screen and
the console background) with the chosen options, or with every value of one option
(`-Sweep Model`, `-Sweep Sharpen`, ...; "Compare in preview" in the window), and opens a page
with them side by side with the original: zoom, nearest or smooth scaling, a before/after
slider between any two, and the command line that runs the full job with each set. Earlier
previews stay on the page (`-PreviewReset` starts it over); `-PreviewNames` picks other
samples by pak path. The window and page are shared with the cinematics tool
(`tools/upscale-common`). Changing an option and running again re-finishes every image from
the kept AI outputs; a new `-Model` upscales again.

Options: `-Pics` also upscales the menu, HUD and console pics. Real-ESRGAN alone misspells
and smears their text, so pics are a hybrid: the AI result is kept for the background, but
wherever it no longer matches the original (its 4x4 block average is off) and, in the text
pics (`text_pics` in `q2texprep.c`: quit, help, inventory, menu banners and items, HUD
digits, console font...), on every high-contrast pixel, the original is drawn smoothly
scaled (Lanczos-3 on premultiplied alpha), which keeps every glyph's shape without the
pixel stair steps that Scale4x, used before, drew 4x as big. Small or dim lettering
(steps under 48) is caught where fainter steps cluster (8 or more over 20 in a 7x7 window),
and that whole patch is drawn the same way. Their cut-outs are smoothed
the same way too. Wall textures and model skins with lettering (`text_textures`:
signs, exit boards, labelled panels, stencilled crates and doors, the rocket and bomb
markings) are finished the same way as the text pics, and get no grain, which would
speckle the letters. Signs that are mostly lettering (`text_signs`: exit and level-end boards,
base1's "INSTALLATION") are the original smoothly scaled, with no AI at all. The console and menu font (`pics/conchars`) uses no AI: each 8x8 glyph is
scaled on its own (Lanczos) and its coverage put through a steep curve around 50%, so the
letters keep their exact shapes with clean, smooth outlines. `-Pics` also makes a 16:9 console
background (`pics/conback_wide.png`): `q2texprep wide-prep` puts the upscaled 4:3 original in
the middle of a 16:9 canvas, Stable Diffusion 1.5 inpainting
([stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp), Vulkan, with
`outpaint.dgl`) paints the strips either side, Real-ESRGAN sharpens them, and
`q2texprep wide-finish` puts the full-resolution original in the middle. By default it then fills each side from the original's own outer fifth, because the painted strips came out as smeared horizontal streaks that no matching hid. Each side is two layers: the shading, each row's blurred average colour of that band, so the original's top-to-bottom shading carries on; and the grain, the band's fine detail in square patches (1/15 of the height) copied from random places of the band near the same height (the same rows near the top and bottom, so the border lines carry on), overlapping by a quarter and blended with the sum divided by the root of the summed squared weights so the grain keeps its strength. Only the first texel's width next to the original reflects it, fading into the patches, so the seam has no step. The original's outermost 3 columns, more where they differ from the band behind them by over 5%, are replaced too, so the upscaler's edge artefacts don't show as a line. PR #47 reflected the whole band about the edge, which zoomed in showed the middle's grain mirrored next to each seam, like a kaleidoscope. The random numbers have a fixed seed, so a rerun gives the same file. With `--ai-sides` it keeps the painted strips instead and matches them to the original's outer band (each channel's mean, and its spread over 8x8 blocks with the gain kept within 0.67–1.5, then the brightness step at the seam per row, faded out over 160 pixels, and the fine grain, up to the whole original's), repeating the 4th row over the outer 3 to drop the stripe there. `wide-finish` also takes a finished `conback_wide.png` as its first argument, to touch up an existing one without running Stable Diffusion again. That step
runs on the GPU. On a GTX 1080 Ti one full-size sampling step can outrun Windows'
2-second driver timeout ("device lost", nvlddmkm event 153); if so, rerun it, or raise
Windows' `TdrDelay`. Sampling on the CPU avoided that but painted the sides almost black
with a hard seam, so it isn't used. It
downloads stable-diffusion.cpp and the 4.3 GB inpainting model on first use; `-NoWide` skips it. `-Mod xatrix` (or `rogue`,
etc.) does a mission pack; `-Tile 200` if the GPU runs out of memory. Re-running resumes.

Other systems: `q2texprep export <gamedir>/baseq2 work <gamedir>/baseq2/upscaled`, then
`realesrgan-ncnn-vulkan -i work/in -o work/out -n realesrgan-x4plus -s 4 -f png`, then
`q2texprep finish work <gamedir>/baseq2/upscaled`. `finish` takes `--ai-dir <dir>` (the AI's outputs under the
work folder, default `out`), `--scale 2|4`, `--sharpen <n>`, `--text safe|ai`, `--no-restore` and
`--grain <n>|--no-grain`; `export --redo` exports images that already have a result too;
`q2texprep smooth <in> <out>` scales a folder 4x without AI; `q2texprep fit <png> <height>`
resizes a finished pic; `q2texprep originals <work> <dir>` writes the originals as PNGs.

`finish` checks each result's contrast at the original size: Real-ESRGAN smooths fine dither
(diamond plate, rust, grain) as if it were noise, so anything left with under 70% of the
original's luma standard deviation is back-projected (the original minus the shrunk result,
grown bilinearly and added, three passes) and reported as "contrast 0.16x, restored to
0.9x"; if it still falls short the original is kept. It also checks colour the same way: the AI models wash out the original's
speckles of colour (blue-grey flecks on brown rust) even where the brightness survives, so a
wall or skin left with under 70% of the original's colour spread (Cb and Cr) gets only the
colour of the difference back-projected ("colour 0.52x, restored to 0.90x"); lettering is
left alone. `keep_original` in `q2texprep.c` lists
images that keep the original outright because the AI invents content (armor, key and
bandolier HUD icons, `env/space1*`, the explosion skin); warp liquids are skipped by their
SURF_WARP flag. `export` removes an earlier upscale of any of these. `finish` also adds fine grit to walls and skins: Real-ESRGAN makes plain painted metal,
grips and panels smooth and plasticky, and the original's own pixels would be blocky at
4x, so it synthesises noise at the full resolution (seeded from the texture's name, a
[1 2 1]-softened 2-3 pixel grit, wrapped on walls) and adds it to plain areas only: where
the original's local detail (the median size, over 5x5, of its difference from the 3x3
median) is low it adds 4 luma levels, fading to none on busy detail such as markings or
dither, less what the result already has, in proportion to each colour channel, and on
skins only inside the UV islands. `--grain <n>` (`-Grain` in the script) scales it (default 1), and `--no-grain` (`-NoGrain`) leaves it out. `export` pads model skins: it reads
the UV triangles of the `.md2` that uses each skin (for player skins, their folder's
`tris.md2` or `weapon.md2`; it says so when no model uses a skin) and paints the unused gutter with the islands' edge colours, so
the black gutter doesn't darken the seams. When an image's input changes like this,
`export` deletes Real-ESRGAN's stale result for it, so delete the skins under `upscaled`
and re-run to redo them. To apply a newer
`q2texprep` to textures already made, delete `upscaled` (keep the work folder) and run the
script again: only the finish step is redone for images Real-ESRGAN already did.

The outputs are derived from id Software's data. Keep them on your own machine; never
commit or share them.

Supported in the OpenGL and Vulkan renderers (Vulkan runs the OpenGL renderer's own image
code), and in the software renderer when its texture look is true colour
(`sw_texfilter 1`): there "world graphics" draws walls near the camera at twice the original
resolution, area-averaged from the same files (`ref_shared/r_upscaled.h`), and model skins
(view weapons included) at the files' own 4x.
The menu, HUD and console art (`-Pics`, `r_upscaled_pics 1`) is drawn in true colour there
too. Farther walls (smaller mips), water, translucent surfaces, sprites and skies stay
original in the software renderer.
