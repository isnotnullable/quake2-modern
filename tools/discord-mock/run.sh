#!/bin/sh
# Builds and runs the Discord, invite-link and game-data tests, the Discord
# ones against mock_discord.py (Linux, macOS).
# Needs a C compiler and Python 3.  Usage: tools/discord-mock/run.sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
work=$(mktemp -d)
trap 'kill $mock 2>/dev/null; rm -rf "$work"' EXIT
mkdir "$work/mock" "$work/scratch"

# sdl/gamedata.c against a stand-in for the few SDL calls it makes
${CC:-cc} -std=gnu99 -Wall -Wno-unused-parameter -g -I"$here/sdlshim" \
  -c -o "$work/gamedata.o" "$root/sdl/gamedata.c"
${CC:-cc} -std=gnu99 -fwrapv -fno-strict-aliasing -fno-delete-null-pointer-checks -Wall -Wno-unused-parameter -Wno-unknown-pragmas -g \
  -o "$work/test_discord" \
  "$here/test_discord.c" "$root/client/cl_discord.c" "$root/client/discord_rpc.c" \
  "$root/client/cl_links.c" "$root/sdl/discord_ipc.c" "$root/sdl/links_sdl.c" \
  "$work/gamedata.o" "$root/game/q_shared.c" -lm

python3 "$here/mock_discord.py" "$work/mock" "$work/mock.log" &
mock=$!
i=0
while [ ! -S "$work/mock/discord-ipc-0" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done

"$work/test_discord" "$work/mock" "$work/mock.log" "$work/scratch"
