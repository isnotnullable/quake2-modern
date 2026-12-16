# Discord tests

Tests for the engine's Discord code (Rich Presence, Join, Ask to Join; see
[Discord integration](../../MODERN_CHANGES.md#discord-integration)) that
need neither Discord nor the game data.

- `mock_discord.py` stands in for the Discord app: it listens on the same
  Unix socket the app uses (`discord-ipc-0`), answers the handshake, logs
  every message it receives, and plays a short script once the client asks
  for join events: a ping, a Join with a good secret, a Join whose secret
  tries to slip in a console command, and an Ask to Join request. Accepting
  the request makes it close the connection, so reconnecting is tested too.
- `test_discord.c` unit-tests `client/discord_rpc.c` (frames, JSON, messages,
  join secrets, LAN addresses), then runs `client/cl_discord.c` and
  `sdl/discord_ipc.c` against the mock with the engine stubbed and a fake
  clock: silence while Discord is away, finding it once it starts, presence
  in the menus, single player, multiplayer and hosting, the update rate
  limit, Join only for public addresses, the bad secret refused, the request
  accepted, reconnecting, the launch command registered and removed, and
  everything cleared and quiet when turned off. It also tests the invite
  links (`client/cl_links.c`, `sdl/links_sdl.c`): parsing `q2modern://`
  links and refusing bad ones, one running copy taking links from a second,
  the link registered and removed, `invite` for a remote server, LAN and
  hosting, the `cl_discord 3` buttons, and finding the game data
  (`sdl/gamedata.c`) in a fake Steam library, a remembered folder and next
  to the game. `sdlshim/` stands in for SDL, so no window opens.

Run it on Linux or macOS (a C compiler and Python 3):

    tools/discord-mock/run.sh

CI runs it on every push, with AddressSanitizer and UBSan. The Windows named
pipe is compiled by the Windows builds but only tested against the real
Discord app.
