#!/bin/sh
# Render-parity run: play demos with test_shots and collect the screenshots.
#   tools/rendertest/run.sh <game dir> <out dir> <ref: soft|gl|vk> <demo>...
# Demos are names under baseq2/demos (without .dm2).  Runs headless with
# xvfb-run when there is no display.  Extra settings: RT_ARGS="+set x y".
# Shots land in <out>/<demo>/<ref>_<seconds>.png (needs python3 + Pillow).
set -e
game=$1; out=$2; ref=$3; shift 3
here=$(cd "$(dirname "$0")" && pwd)
interval=${RT_INTERVAL:-30}
w=${RT_WIDTH:-1920}; h=${RT_HEIGHT:-1080}
case $ref in
	soft) extra="+set sw_texfilter 1" ;;
	*) extra="" ;;
esac
wrap=""
[ -z "$DISPLAY" ] && wrap="xvfb-run -a -s \"-screen 0 ${w}x${h}x24\""
for demo in "$@"; do
	find "$game" -path "*/scrnshot/rt_*" -delete 2>/dev/null || true
	echo "== $demo ($ref)"
	start=$(date +%s)
	eval timeout ${RT_TIMEOUT:-1800} $wrap "\"$game/quake2\"" +set test_shots $interval +set test_shotname rt \
		+set vid_ref $ref $extra +set vid_fullscreen 0 +set sw_mode -1 +set gl_mode -1 \
		+set r_customwidth $w +set r_customheight $h +set s_initsound 0 $RT_ARGS \
		+demomap $demo.dm2 > "$out/$demo.$ref.log" 2>&1 || true
	echo "   $(($(date +%s) - start)) s"
	mkdir -p "$out/$demo"
	python3 -I "$here/collect.py" "$game" "$out/$demo" "$ref"
done
