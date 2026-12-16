#!/bin/sh
# Renderer test suite (Linux, headless under Xvfb; GL and Vulkan through Mesa)
#
#   tools/rendertest/run-suite.sh <game dir> <out dir> [renderers] [demos...]
#
# <game dir> holds the built quake2, ref_*.so, rtcompare and baseq2/ (your own
# pak files, game.so, and the demos in baseq2/demos/).  renderers is a
# comma list, "soft,gl,vk" by default.  With no demos named, every demo in
# demos.txt runs.  Each demo plays once in every renderer at the same time,
# CAPTURE_FPS (100) frames of game time a second, at 1280x720 (MODE=13).
#
# With two or more renderers rtcompare compares them frame by frame:
# <out>/<demo>.csv, .json, worst-frame pictures and (VIDEO=N, every Nth
# frame, 0 for none) <out>/<demo>.mp4.  Every renderer also writes its own
# frame hashes, <out>/<demo>_<renderer>.frames.csv, which
# compare-hashes.py checks against another run or another machine.
set -e
game=$(cd "$1" && pwd); out=$(mkdir -p "$2" && cd "$2" && pwd); shift 2
refs=${1:-soft,gl,vk}; [ $# -gt 0 ] && shift
here=$(cd "$(dirname "$0")" && pwd)
fps=${CAPTURE_FPS:-100}; mode=${MODE:-13}; video=${VIDEO:-4}; port=${PORT:-5800}
demos=${*:-$(grep -v '^#' "$here/demos.txt" | awk 'NF {print $1}')}
n=$(echo "$refs" | tr ',' '\n' | grep -c .)
export SDL_VIDEO_FORCE_EGL=1 LIBGL_ALWAYS_SOFTWARE=1
for demo in $demos; do
	echo "$demo: $refs"
	if [ "$n" -gt 1 ]; then
		"$game/rtcompare" --port "$port" --streams "$n" --out "$out/$demo" --video "$video" \
			--order "$refs" > "$out/$demo.rtcompare.log" 2>&1 &
		cmp=$!
		sleep 1
		send="+set capture_send 127.0.0.1:$port"
	else
		send=""
	fi
	for ref in $(echo "$refs" | tr ',' ' '); do
		xvfb-run -a -s "-screen 0 1920x1080x24" "$game/quake2" +set basedir "$game" \
			+set vid_ref "$ref" +set sw_texfilter 1 +set sw_mode "$mode" +set gl_mode "$mode" \
			+set vid_fullscreen 0 +set s_initsound 0 +set test_background 2 \
			+set capture_fps "$fps" +set capture_quit 1 $send \
			+capture "$demo.dm2" "$out/${demo}_$ref" > "$out/${demo}_$ref.log" 2>&1 &
	done
	wait
	tail -4 "$out/$demo.rtcompare.log" 2>/dev/null || true
	for ref in $(echo "$refs" | tr ',' ' '); do
		echo "  $ref: $(($(wc -l < "$out/${demo}_$ref.frames.csv") - 2)) frames"
	done
done
