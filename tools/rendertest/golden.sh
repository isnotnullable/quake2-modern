#!/bin/sh
# Golden-image run for CI: a few seconds of each map in every renderer, shot
# at fixed game times (test_shots on a map: deterministic, monsters included).
#   tools/rendertest/golden.sh <game dir> <out dir> [map...]
# Writes <out>/<map>/<ref>_<sec>.png.  Defaults to the demo version's maps.
set -e
game=$1; out=$2; shift 2
maps=${*:-base1 base2 base3}
here=$(cd "$(dirname "$0")" && pwd)
w=${RT_WIDTH:-1280}; h=${RT_HEIGHT:-720}
wrap=""
[ -z "$DISPLAY" ] && wrap="xvfb-run -a -s \"-screen 0 ${w}x${h}x24\""
for map in $maps; do
	mkdir -p "$out/$map"
	for ref in soft gl vk; do
		extra=""; [ $ref = soft ] && extra="+set sw_texfilter 1"
		find "$game" -path "*/scrnshot/rt_*" -delete 2>/dev/null || true
		eval timeout 300 $wrap "\"$game/quake2\"" +set test_shots 2 +set test_shotcount 4 +set test_shotname rt \
			+set vid_ref $ref $extra +set vid_fullscreen 0 +set sw_mode -1 +set gl_mode -1 \
			+set r_customwidth $w +set r_customheight $h +set s_initsound 0 \
			+map $map > "$out/$map/$ref.log" 2>&1 || true
		echo "== $map $ref: $(python3 -I "$here/collect.py" "$game" "$out/$map" "$ref")"
	done
done
