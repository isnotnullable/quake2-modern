# AI-upscaled cinematics

Makes the videos for **Options > cinematics > AI upscaled** (`cin_mode 2`) from the
original 1997 `.cin` files only. No remaster footage is used.

Pipeline per video: ffmpeg unpacks the 320x240 14 fps frames and audio, RIFE v4.6
interpolates to 28 fps, Real-ESRGAN `realesr-animevideov3` upscales 4x to 1280x960
(a video model, so it stays stable from frame to frame and cleans up the 8-bit palette
dithering), and `ogvenc` (Xiph's reference encoder, built from `ogvenc/`) writes Ogg Theora + Vorbis to
`baseq2/video/ai/<name>.ogv`. ffmpeg's own Theora encoder is not used because it drops frames.

Windows (any Vulkan GPU; downloads Real-ESRGAN, RIFE and ffmpeg on first run, and needs
`ogvenc.exe` built with `cmake -S tools/upscale-cinematics/ogvenc -B build-ogvenc` in its `bin`
folder):

```powershell
powershell -ExecutionPolicy Bypass -File tools\upscale-cinematics\upscale.ps1 -GameDir G:\Games\q2modern
```

Linux: `upscale.sh <dir with .cin files> <output dir>` with `realesrgan-ncnn-vulkan`,
`rife-ncnn-vulkan`, `ogvenc` and ffmpeg.

Options: `-Model realesrgan-x4plus` keeps more texture but is a still-image model (some
shimmer, ~10x slower); `-Interp 0` keeps the original 14 fps.

The outputs are derived from id Software's videos. Keep them on your own machine;
never commit or share them.
