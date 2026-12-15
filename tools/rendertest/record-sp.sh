#!/bin/sh
# Records the suite's five scripted single-player demos (sp_*.dm2) from your
# own game files:
#
#   tools/rendertest/record-sp.sh <game dir>
#
# Each loads a map with god mode and every weapon, then sp-body1.cfg and
# sp-body2.cfg walk, turn, look up and down and fire every weapon at the
# monsters for about 67 s, under fixedtime 10.  The demos land in
# <game dir>/baseq2/demos/.  A recording is a fixed file once made: the
# game's own randomness (monsters) differs from one recording to the next,
# but every playback of the same file is frame-exact.
set -e
game=$(cd "$1" && pwd); here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$game/baseq2/rec"
cp "$here/sp-body1.cfg" "$here/sp-body2.cfg" "$game/baseq2/rec/"
export SDL_VIDEO_FORCE_EGL=1
for m in base1 mine1 power1 city1 space; do
	printf 'set fixedtime 10\nmap %s\nwaitready\nwait 50\nrecord sp_%s\nexec rec/sp-body1.cfg\nexec rec/sp-body2.cfg\n' \
		"$m" "$m" > "$game/baseq2/rec/go_$m.cfg"
	xvfb-run -a -s "-screen 0 1280x720x24" "$game/quake2" +set basedir "$game" +set vid_ref soft \
		+set vid_fullscreen 0 +set s_initsound 0 +set test_background 2 +set deathmatch 0 \
		+exec "rec/go_$m.cfg" > "$game/baseq2/rec/sp_$m.log" 2>&1 &
done
wait
ls -l "$game"/baseq2/demos/sp_*.dm2
