# AI-upscaled textures

Makes the textures for **Video > world graphics: AI upscaled** (`r_upscaled 1`) and
**Video > menu and HUD art: AI upscaled** (`r_upscaled_pics 1`) from the original game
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
digits, console font...), on every high-contrast pixel, the original is drawn with Scale4x,
which keeps every glyph pixel-exact and rounds diagonal steps. Their cut-outs use Scale4x
too. `-Pics` also makes a 16:9 console
background (`pics/conback_wide.png`): `q2texprep wide-prep` puts the upscaled 4:3 original in
the middle of a 16:9 canvas, Stable Diffusion 1.5 inpainting
([stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp), Vulkan, with
`outpaint.dgl`) paints the strips either side, Real-ESRGAN sharpens them, and
`q2texprep wide-finish` puts the full-resolution original back in the middle. That step
downloads stable-diffusion.cpp and the 4.3 GB inpainting model on first use; `-NoWide` skips it. `-Mod xatrix` (or `rogue`,
etc.) does a mission pack; `-Tile 200` if the GPU runs out of memory. Re-running resumes.

Other systems: `q2texprep export <gamedir>/baseq2 work <gamedir>/baseq2/upscaled`, then
`realesrgan-ncnn-vulkan -i work/in -o work/out -n realesrgan-x4plus -s 4 -f png`, then
`q2texprep finish work <gamedir>/baseq2/upscaled`.

The outputs are derived from id Software's data. Keep them on your own machine; never
commit or share them.

Supported in the OpenGL renderer. The software and Vulkan renderers will read the same files
(`ref_shared/r_upscaled.h`); they don't yet.
