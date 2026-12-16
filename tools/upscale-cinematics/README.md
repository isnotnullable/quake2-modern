# AI-upscaled cinematics

Makes the videos for **Options > cinematics > version: AI upscaled** (`cin_mode 2`) from the
original 1997 `.cin` files only. No remaster footage is used.

Pipeline per video: ffmpeg unpacks the 320x240 14 fps frames and audio, an optional
denoise smooths the 8-bit palette dithering, RIFE v4.6 interpolates to 28 fps,
Real-ESRGAN `realesr-animevideov3` upscales 4x to 1280x960 (a video model, so it stays
stable from frame to frame), and ffmpeg optionally debands, scales to the output size
(Lanczos), sharpens and adds grain, and encodes Ogg Theora + Vorbis to
`baseq2/video/ai/<name>.ogv`.

## Settings window and previews

```powershell
powershell -ExecutionPolicy Bypass -File tools\upscale-cinematics\upscale.ps1 -Gui
```

The window has every option below on two tabs (Upscale, Output) and remembers your
last choices (`upscale-options.json` next to the script). **Preview** upscales a few
sample frames from the videos (and, with a clip length set, a few seconds of moving
video) with those settings and opens a page in your browser: the original and every
setting you have previewed so far side by side, zoom from fit to 8x, nearest or smooth
scaling, a before/after slider (click two captions) and, for each setting, the command
line that makes the full set with it. **Compare in preview** makes one preview per value
of one option (every model; denoise 0/2/4/6/10; sharpen 0 to 1 in quarters; grain
0/4/8/12/20). **Run full** makes all the
videos. Without the window: `-Preview` (with `-Sweep <option>`), and `-PreviewReset`
starts the page over. Previews live in `upscale-work\preview`.

| Option | Default | What it does |
|---|---|---|
| `-Model` | `realesr-animevideov3` | `realesrgan-x4plus` keeps more texture but is a still-image model (some shimmer, ~10x slower); `realesrgan-x4plus-anime` gives flat, clean shading; `lanczos` is no AI, for comparison |
| `-Denoise 0..10` | 0 | hqdn3d before upscaling, against the palette dithering; higher loses fine detail |
| `-Interp` | `rife-v4.6` | `rife-v4`, `rife-anime`, or `none` to keep 14 fps |
| `-Resolution` | `desktop` | output size, see below |
| `-Stretch` | off | fill the size instead of fitting 4:3 inside it |
| `-Deband` | on | smooths stepped gradients from the 256-colour palette in dark backgrounds, edges untouched; `-Deband:$false` turns it off |
| `-Sharpen 0..1` | 0.25 | unsharp mask at the output size; above 0.5 the old dithering comes back, and 1 leaves faint halos round small highlights |
| `-Grain 0..20` | 0 | fine moving film grain at the output size |
| `-Quality 0..10` | 9 | Theora quality |

Each combination of model, denoise and interpolation keeps its own frames in the work
folder, so going back to one costs nothing, and changing only the output options
(size, deband, sharpen, grain, quality) re-encodes from the kept frames, a minute or two
per video. A video is re-made when its settings differ from the ones it was made with.

What the previews showed on the owner's PC (6 frames at 1920x1440, GTX 1080 Ti): the model
matters most. animevideov3 removes the dithering and keeps edges clean, with slightly
blotchy dark flat areas; x4plus is crisper and more "plastic"; x4plus-anime is flattest,
with the strongest contour steps in dark gradients; Lanczos keeps the dither as a checker
texture. Deband softens those contour steps without touching edges, so it is on by
default, with sharpen 0.25 to win back the little softness it adds. Grain is off by
default: 8 to 12 looks like film and hides the smooth "plastic" look and the contour
steps, 20 is heavy. Denoise changes little at low values, so the comparison steps go up
to 10. RIFE warps fast debris a little (the end cinematic); slow
pans stay stable.

Output size: your desktop resolution by default, or any size with `-Resolution WxH`
(Linux: `RES=WxH`). The picture keeps its 4:3 shape and fits inside that size, so a
2560x1440 desktop gives 1920x1440 and 3840x2160 gives 2880x2160; `-Stretch` (`STRETCH=1`)
fills the size exactly. Above 1280x960 the extra pixels come from Lanczos, not the AI
model, and larger videos take more CPU to play (2880x2160 is about 3x the decode work
of the remaster's 1080p). Running again with a different size re-encodes only, from the
frames kept in the work folder, a minute or two per video; delete the work folder and
it upscales from scratch.

Windows (any Vulkan GPU; downloads Real-ESRGAN, RIFE and ffmpeg on first run):

```powershell
powershell -ExecutionPolicy Bypass -File tools\upscale-cinematics\upscale.ps1 -GameDir G:\Games\q2modern
```

`-GameDir` can be left out when the script sits in the game folder's
`tools\upscale-cinematics`.

Linux: `upscale.sh <dir with .cin files> <output dir>` with `realesrgan-ncnn-vulkan`,
`rife-ncnn-vulkan` and an ffmpeg with libtheora/libvorbis; `RES`, `STRETCH`, `DEBAND`,
`SHARPEN`, `GRAIN`, `MODEL`, `INTERP` (1 or 0) and `QUALITY` set the options (no window or previews).

On a GTX 1080 Ti all 11 videos take about 31 minutes (the 3.5-minute intro about
13 of them) and come to about 170 MB. If RIFE stops with an error partway through a
video, run the script again: it resumes, and a re-run has always gone through.

The outputs are derived from id Software's videos. Keep them on your own machine;
never commit or share them.
