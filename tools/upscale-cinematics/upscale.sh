#!/usr/bin/env bash
# Make AI-upscaled versions of the Quake II cinematics from the ORIGINAL .cin
# files only (no remaster footage), for cin_mode 2.
#
#   upscale.sh <dir with the .cin files> <output dir> [name ...]
#
# Pipeline per video:
#   1. ffmpeg unpacks the 320x240 14 fps frames and the 22 kHz audio
#   2. RIFE (rife-ncnn-vulkan) doubles the frame rate to 28 fps
#   3. Real-ESRGAN (realesrgan-ncnn-vulkan, realesr-animevideov3) upscales
#      every frame 4x to 1280x960
#   4. ogvenc (Xiph's encoder) writes Ogg Theora + Vorbis: <output>/<name>.ogv
# Copy the results to baseq2/video/ai/.  They are derived from id Software's
# videos: keep them on your own machine, never commit or share them.
#
# Needs ffmpeg, ogvenc (build it from ogvenc/) and the two ncnn-vulkan tools
# (github.com/xinntao/Real-ESRGAN releases, github.com/nihui/rife-ncnn-vulkan
# releases).  Set REALESRGAN and RIFE to their executables if they are not on
# PATH.  Any Vulkan device works; a GPU is ~100x faster than a CPU.
set -euo pipefail

SRC=${1:?cin dir}; OUT=${2:?output dir}; shift 2
REALESRGAN=${REALESRGAN:-realesrgan-ncnn-vulkan}
RIFE=${RIFE:-rife-ncnn-vulkan}
OGVENC=${OGVENC:-ogvenc}     # built from ogvenc/ next to this script
MODEL=${MODEL:-realesr-animevideov3}
RIFE_MODEL=${RIFE_MODEL:-rife-v4.6}
INTERP=${INTERP:-1}          # 0 = keep 14 fps
QUALITY=${QUALITY:-9}        # theora quality 0-10
WORK=${WORK:-$OUT/work}

names=("$@")
if [ ${#names[@]} -eq 0 ]; then
	for f in "$SRC"/*.cin; do names+=("$(basename "$f" .cin)"); done
fi
mkdir -p "$OUT" "$WORK"

for n in "${names[@]}"; do
	[ -f "$OUT/$n.ogv" ] && { echo "$n: done already"; continue; }
	w="$WORK/$n"; mkdir -p "$w/src" "$w/interp" "$w/up"
	echo "== $n"
	if [ ! -f "$w/audio.wav" ]; then
		ffmpeg -v error -y -i "$SRC/$n.cin" -an "$w/src/%06d.png" || true   # trailing junk in some .cin: ignore
		ffmpeg -v error -y -i "$SRC/$n.cin" -vn -map_metadata -1 -fflags +bitexact -flags:a +bitexact \
			-c:a pcm_s16le "$w/audio.wav" || true
	fi
	frames=$(ls "$w/src" | wc -l)
	fps=14; in="$w/src"
	if [ "$INTERP" = 1 ]; then
		if [ "$(ls "$w/interp" | wc -l)" -lt $((frames * 2)) ]; then
			"$RIFE" -i "$w/src" -o "$w/interp" -m "$(dirname "$(command -v "$RIFE")")/$RIFE_MODEL" \
				-n $((frames * 2)) -f %08d.png
		fi
		fps=28; in="$w/interp"
	fi
	# realesrgan skips nothing, so resume by moving finished inputs aside
	todo="$w/todo"; rm -rf "$todo"; mkdir -p "$todo"
	for f in "$in"/*.png; do b=$(basename "$f"); [ -s "$w/up/$b" ] || ln "$f" "$todo/$b" 2>/dev/null || cp "$f" "$todo/$b"; done
	if [ -n "$(ls "$todo")" ]; then
		"$REALESRGAN" -i "$todo" -o "$w/up" -n "$MODEL" -s 4 -f png \
			-m "$(dirname "$(command -v "$REALESRGAN")")/models"
	fi
	if [ "$(ls "$w/up" | wc -l)" -ne "$(ls "$in" | wc -l)" ]; then
		echo "$n: upscaling did not finish" >&2; exit 1
	fi
	pattern=%08d.png; [ "$INTERP" = 1 ] || pattern=%06d.png
	# ffmpeg's own Theora encoder drops frames: use Xiph's (see ogvenc/)
	ffmpeg -v error -framerate $fps -i "$w/up/$pattern" -pix_fmt yuv420p -f yuv4mpegpipe - |
		"$OGVENC" -v "$QUALITY" -a 6 -k 64 -o "$OUT/$n.ogv.tmp.ogv" "$w/audio.wav" -
	mv "$OUT/$n.ogv.tmp.ogv" "$OUT/$n.ogv"
	echo "$n: $OUT/$n.ogv"
done
