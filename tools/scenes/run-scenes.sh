#!/bin/sh
# Renders every scene in each renderer and saves the screenshots as PNGs.
#
#   tools/scenes/run-scenes.sh <game dir> <out dir> [renderers...]
#
# <game dir> holds the built quake2, ref_*.so and baseq2/ (with your own
# pak files and game.so). Runs headless under Xvfb at 2560x1440; GL uses
# Mesa through EGL. Needs xvfb-run and Python 3 with Pillow. Scenes are the
# *.cfg files next to this script (copied to baseq2/scenes/).
set -e
game=$(cd "$1" && pwd); out=$2; shift 2
refs=${*:-soft gl}
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$out" "$game/baseq2/scenes"
cp "$here"/*.cfg "$game/baseq2/scenes/"
export SDL_VIDEO_FORCE_EGL=1 LIBGL_ALWAYS_SOFTWARE=1
for cfg in "$here"/*.cfg; do
	scene=$(basename "$cfg" .cfg)
	case $scene in _*) continue;; esac
	for ref in $refs; do
		rm -rf "$game/baseq2/scrnshot"
		timeout 180 xvfb-run -a -s "-screen 0 2560x1440x24" "$game/quake2" \
			+set basedir "$game" +set vid_ref "$ref" +set sw_texfilter 1 \
			+set sw_mode 17 +set gl_mode 17 +set vid_fullscreen 0 \
			+set s_initsound 0 +exec "scenes/$scene.cfg" > "$out/$scene-$ref.log" 2>&1 || true
		shot=$(ls "$game"/baseq2/scrnshot/* 2>/dev/null | head -1)
		if [ -n "$shot" ]; then
			python3 -c "import sys; from PIL import Image; Image.open(sys.argv[1]).convert('RGB').save(sys.argv[2])" "$shot" "$out/$scene-$ref.png"
			echo "$scene $ref: ok"
		else
			echo "$scene $ref: no screenshot (see $out/$scene-$ref.log)"
		fi
	done
done
