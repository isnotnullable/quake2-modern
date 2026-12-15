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
powershell -ExecutionPolicy Bypass -File tools\upscale-textures\upscale-textures.ps1 -GameDir G:\Games\q2modern
```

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
`q2texprep wide-finish` puts the full-resolution original in the middle. By default it then fills each side with the original's own outer band, reflected about its edge (its outermost 3 columns, more where they differ from the band behind them by over 5%, are reflected over too, so the upscaler's edge artefacts don't show as a line at the axis), because the painted strips came out as smeared horizontal streaks that no matching hid; the result has no seam and the same grain. With `--ai-sides` it keeps the painted strips instead and matches them to the original's outer band (each channel's mean, and its spread over 8x8 blocks with the gain kept within 0.67–1.5, then the brightness step at the seam per row, faded out over 160 pixels, and the fine grain, up to the whole original's), repeating the 4th row over the outer 3 to drop the stripe there. `wide-finish` also takes a finished `conback_wide.png` as its first argument, to touch up an existing one without running Stable Diffusion again. That step
runs on the GPU. On a GTX 1080 Ti one full-size sampling step can outrun Windows'
2-second driver timeout ("device lost", nvlddmkm event 153); if so, rerun it, or raise
Windows' `TdrDelay`. Sampling on the CPU avoided that but painted the sides almost black
with a hard seam, so it isn't used. It
downloads stable-diffusion.cpp and the 4.3 GB inpainting model on first use; `-NoWide` skips it. `-Mod xatrix` (or `rogue`,
etc.) does a mission pack; `-Tile 200` if the GPU runs out of memory. Re-running resumes.

Other systems: `q2texprep export <gamedir>/baseq2 work <gamedir>/baseq2/upscaled`, then
`realesrgan-ncnn-vulkan -i work/in -o work/out -n realesrgan-x4plus -s 4 -f png`, then
`q2texprep finish work <gamedir>/baseq2/upscaled`.

`finish` checks each result's contrast at the original size: Real-ESRGAN smooths fine dither
(diamond plate, rust, grain) as if it were noise, so anything left with under 70% of the
original's luma standard deviation is back-projected (the original minus the shrunk result,
grown bilinearly and added, three passes) and reported as "contrast 0.16x, restored to
0.9x"; if it still falls short the original is kept. `keep_original` in `q2texprep.c` lists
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
code), and in the software renderer when its texture filter (true colour, `sw_texfilter 1`)
is on: there "world graphics" draws walls near the camera at twice the original
resolution, area-averaged from the same files (`ref_shared/r_upscaled.h`), and model skins
(view weapons included) at the files' own 4x.
The menu, HUD and console art (`-Pics`, `r_upscaled_pics 1`) is drawn in true colour there
too. Farther walls (smaller mips), water, translucent surfaces, sprites and skies stay
original in the software renderer.
