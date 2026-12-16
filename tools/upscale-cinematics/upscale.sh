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
#   4. ffmpeg scales to the output size (Lanczos) and encodes Ogg Theora +
#      Vorbis: <output>/<name>.ogv
# Output size: RES=desktop (default: the screen size xrandr or xdpyinfo
# reports, 1280x960 without a display) or RES=WxH.  The 4:3 picture fits
# inside it (2560x1440 gives 1920x1440); STRETCH=1 fills WxH exactly.  Above
# 1280x960 the extra detail is Lanczos, not AI.  A video already made at
# another size is re-encoded from the frames kept in the work folder.
# Look: DEBAND=1 (default; 0 turns it off) smooths palette banding,
# SHARPEN=0..1 (unsharp mask) and GRAIN=0..20 (film grain) apply at the output size.  The
# Windows script also has a settings window and previews (upscale.ps1 -Gui).
# Copy the results to baseq2/video/ai/.  They are derived from id Software's
# videos: keep them on your own machine, never commit or share them.
#
# Needs ffmpeg (with libtheora and libvorbis) and the two ncnn-vulkan tools
# (github.com/xinntao/Real-ESRGAN releases, github.com/nihui/rife-ncnn-vulkan
# releases).  Set REALESRGAN and RIFE to their executables if they are not on
# PATH.  Any Vulkan device works; a GPU is ~100x faster than a CPU.
set -euo pipefail

SRC=${1:?cin dir}; OUT=${2:?output dir}; shift 2
REALESRGAN=${REALESRGAN:-realesrgan-ncnn-vulkan}
RIFE=${RIFE:-rife-ncnn-vulkan}
MODEL=${MODEL:-realesr-animevideov3}
RIFE_MODEL=${RIFE_MODEL:-rife-v4.6}
INTERP=${INTERP:-1}          # 0 = keep 14 fps
QUALITY=${QUALITY:-9}        # theora quality 0-10
WORK=${WORK:-$OUT/work}
RES=${RES:-desktop}
STRETCH=${STRETCH:-0}
DEBAND=${DEBAND:-1}
SHARPEN=${SHARPEN:-0.25}
GRAIN=${GRAIN:-0}

if [ "$RES" = desktop ]; then
	RES=$( (xrandr --current 2>/dev/null | sed -n 's/.*current \([0-9]*\) x \([0-9]*\).*/\1x\2/p'
		xdpyinfo 2>/dev/null | sed -n 's/.*dimensions: *\([0-9]*x[0-9]*\).*/\1/p') | head -n 1)
	[ -n "$RES" ] || { echo "could not read the desktop size; using 1280x960"; RES=1280x960; }
	echo "desktop: $RES"
fi
[[ "$RES" =~ ^([0-9]+)[xX]([0-9]+)$ ]] || { echo "RES must be desktop or WxH, e.g. 2560x1440" >&2; exit 1; }
W=${BASH_REMATCH[1]}; H=${BASH_REMATCH[2]}
if [ "$STRETCH" != 1 ]; then
	if [ $((W * 3)) -ge $((H * 4)) ]; then W=$(( (H * 4 + 1) / 3 )); else H=$(( (W * 3 + 2) / 4 )); fi
fi
W=$((W - W % 2)); H=$((H - H % 2))   # yuv420p needs even sizes
[ "$W" -ge 64 ] && [ "$H" -ge 48 ] || { echo "output size ${W}x$H is too small" >&2; exit 1; }
echo "output: ${W}x$H"
VF="scale=$W:$H:flags=lanczos"
[ "$DEBAND" = 1 ] && VF="deband=1thr=0.02:2thr=0.02:3thr=0.02:range=16:blur=1,$VF"
[ "$SHARPEN" != 0 ] && VF="$VF,unsharp=luma_msize_x=5:luma_msize_y=5:luma_amount=$(awk "BEGIN{print 2*$SHARPEN}")"
[ "$GRAIN" != 0 ] && VF="$VF,noise=c0s=$GRAIN:c0f=t+u"
STAMP="$W x$H $DEBAND $SHARPEN $GRAIN $QUALITY $MODEL $INTERP"

names=("$@")
if [ ${#names[@]} -eq 0 ]; then
	for f in "$SRC"/*.cin; do names+=("$(basename "$f" .cin)"); done
fi
mkdir -p "$OUT" "$WORK"

for n in "${names[@]}"; do
	if [ -f "$OUT/$n.ogv" ]; then
		if [ -f "$WORK/$n/made-with.txt" ]; then have=$(cat "$WORK/$n/made-with.txt")
		else have=$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0:s=x "$OUT/$n.ogv" 2>/dev/null || true)
			[ "$have" = "${W}x$H" ] && have=$STAMP; fi
		[ "$have" = "$STAMP" ] && { echo "$n: done already"; continue; }
		echo "$n: made with other settings, re-making"
	fi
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
	ffmpeg -v error -y -framerate $fps -i "$w/up/$pattern" -i "$w/audio.wav" \
		-vf "$VF" -c:v libtheora -q:v "$QUALITY" -pix_fmt yuv420p -c:a libvorbis -q:a 6 -f ogg "$OUT/$n.ogv.tmp.ogv"
	mv "$OUT/$n.ogv.tmp.ogv" "$OUT/$n.ogv"
	echo "$STAMP" > "$w/made-with.txt"
	echo "$n: $OUT/$n.ogv"
done
