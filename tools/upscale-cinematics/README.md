# AI-upscaled cinematics

Makes the videos for **Options > cinematics > version: AI upscaled** (`cin_mode 2`) from the
original 1997 `.cin` files only. No remaster footage is used.

Pipeline per video: ffmpeg unpacks the 320x240 14 fps frames and audio, RIFE v4.6
interpolates to 28 fps, Real-ESRGAN `realesr-animevideov3` upscales 4x to 1280x960
(a video model, so it stays stable from frame to frame and cleans up the 8-bit palette
dithering), and ffmpeg scales that to the output size (Lanczos) and encodes Ogg Theora +
Vorbis to `baseq2/video/ai/<name>.ogv`.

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

Linux: `upscale.sh <dir with .cin files> <output dir>` with `realesrgan-ncnn-vulkan`,
`rife-ncnn-vulkan` and an ffmpeg with libtheora/libvorbis.

On a GTX 1080 Ti all 11 videos take about 31 minutes (the 3.5-minute intro about
13 of them) and come to about 170 MB. If RIFE stops with an error partway through a
video, run the script again: it resumes, and a re-run has always gone through.

Other options: `-Model realesrgan-x4plus` keeps more texture but is a still-image model (some
shimmer, ~10x slower); `-Interp 0` keeps the original 14 fps.

The outputs are derived from id Software's videos. Keep them on your own machine;
never commit or share them.
