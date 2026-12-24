# quake2-modern

Quake 2 on today's PCs, with the original look, feel and gameplay kept.

This is id Software's GPL source, brought up to the final 3.21 release, with a
modern platform layer and three renderers. Every new feature that changes how
the game looks or plays is an option, and the classic behaviour is always
there. Nothing about how the game plays is changed.

| Software (true colour) | OpenGL | Vulkan |
|---|---|---|
| [![Software renderer, true colour](docs/compare/base1-soft.jpg)](docs/compare/base1-soft.jpg) | [![OpenGL renderer](docs/compare/base1-gl.jpg)](docs/compare/base1-gl.jpg) | [![Vulkan renderer](docs/compare/base1-vk.jpg)](docs/compare/base1-vk.jpg) |

## What this is trying to do

Make the 1997 game easy to pick up for people who didn't grow up with it (no
config files, no console needed, today's screens and hardware) without
turning it into a different game. One rule decides what gets in: **no
gameplay changes and no scope creep**. Anything that would change how the
game plays is cut, or lives only in a separate, optional **Modern** game, and
a single **Pure Q2 / Modern** switch turns every modern extra off or on. The
full rule is in [MODERN_CHANGES.md: Scope rule](MODERN_CHANGES.md#scope-rule).

It is also an experiment: every commit is written by an AI model, with the
owner testing on their own PC, giving feedback and making the calls. How much
that feedback matters is measured in
[Project activity](MODERN_CHANGES.md#with-the-owner-and-alone).

## Highlights

* **Three renderers.** A faster, crash-fixed software renderer that uses every
  CPU core and can draw in true colour like OpenGL; OpenGL; and a new Vulkan
  renderer (any Vulkan 1.1 GPU) that looks the same as OpenGL.
* **Modern display.** Borderless fullscreen, widescreen modes with Hor+ field
  of view, pixel-sharp menus and HUD at any resolution, and an uncapped frame
  rate that leaves movement physics untouched.
* **Optional extras, off by default.** Water reflections in every renderer,
  AI-upscaled textures and menu art, and HD or AI-upscaled cinematics, all
  made on your own PC from your own game files.
* **Pure Q2 or Modern, one switch.** Settings menus for every option, and a
  preset that turns every modern extra off (Pure Q2) or on (Modern).
* **Modern extras, off in Pure Q2.** A separate Modern game (id's game code
  stays untouched) with an objective compass, per-player railgun colours,
  subtitles made on your own PC, and a mod installer that checks every
  download.
* **Fixes.** id's final 3.21 fixes, the long-missing sound effects, a sound
  device choice, WASD and mouselook defaults.
* **64-bit, and old mods still run.** Q2 Modern is 64-bit first: the
  Windows release is the x64 build. Mods with source under a compatible
  licence are built as native 64-bit by CI; mods that exist only as old
  32-bit `gamex86.dll` files run through the
  [bridge32](https://github.com/isnotnullable/bridge32) x86-32 emulator.
* **Discord, without Discord's SDK.** Optional Rich Presence, Join and Ask
  to Join, off by default; not yet checked against the real Discord app.
* **Invite links.** `invite` copies a link to your game. A friend without
  Q2 Modern gets the download from it; on first run Q2 Modern finds their own
  Quake 2 (Steam, GOG or a folder they pick), and the link joins your game.
  No game data is ever shared.
* **Hosting without port forwarding.** When you host a multiplayer game, it
  asks your router to open the port (UPnP / NAT-PMP) and tells you where
  friends can join, or what to do if the router won't.
* **Windows, macOS and Linux** on SDL3, built with CMake.
* **Tools** to benchmark every renderer, script test scenes, compare the
  renderers frame by frame and make the AI-upscaled art.

## Where it stands

Everything in the highlights is on `main` and builds in CI. Windows is played
and tested on the owner's PC; Linux has only been run in a virtual display,
and macOS only builds. The latest Windows release, r527, is 64-bit, loads old 32-bit mods by default and leaves out the test tools a
server could reach (r490 was 32-bit; r496, the first 64-bit one, had the crash below). The full regression of the x64 build against the
32-bit one passed on the owner's PC: the same frames in software and Vulkan
on all 20 test demos, and the 64-bit bugs it found are fixed in r513 ([results](tools/regression/results/2026-12-19-2990wx.md)). A few things are built but
not yet checked in the real world: Discord and invite links against the real Discord app and other PCs, and
the router port opening against a router with UPnP on. The mod installer
works, but its download links are still to fill in. Gloom runs through
bridge32; the original Action Quake 2 DLL needs Winsock, which the bridge32
version used here has only as an add-on that isn't switched on yet. Since PR
#103 a mod that ships only a 32-bit `gamex86.dll` runs it without any
setting, and it can write only in its own folder. Area by area:
[Status at a glance](MODERN_CHANGES.md#at-a-glance).

**Update to the latest release (r527) if you have r490, r496 or r513.** Those have the engine's
test tools built in, and a server you join can use them to run a program on
your PC or write files anywhere you can. r521 and later leave them out
([PR #102](https://github.com/isnotnullable/quake2-modern/pull/102)).

## What's left

* **64-bit:** the full regression of the x64 build passed; next, match the
  32-bit build's software speed, then build the mods that have source as
  native 64-bit, Gloom first.
* **Renderers:** exactly zero differing pixels, Vulkan against OpenGL and
  software against OpenGL (software on demo1 is at 0.70 mean RGB difference
  out of 255, from 7.02; Vulkan at 0.011; next steps in open pull requests;
  see [Renderer fixes](MODERN_CHANGES.md#renderer-fixes)), and more speed
  for the software renderer (the profiling round continues).
* **Multiplayer:** the mods' download links, switching on the invite page
  (GitHub Pages) and deploying the Discord bot for invite links, a server
  browser and optional bots.
* **Controller support**, with no aim assist beyond the original game's.
* **First-run setup**, starting with the Pure Q2 / Modern question.
* **Quality of life:** quicksave slots, a colourblind-friendly HUD.
* **Later:** a generative upscale of the cinematics.

The order and the detail are in the [Plan](MODERN_CHANGES.md#whats-left-at-a-glance).

## Getting it and playing

1. **Get a build.** Download the Windows zip from the
   [latest release](https://github.com/isnotnullable/quake2-modern/releases/latest),
   or the zip for your system from the Artifacts of the latest
   [build run on `main`](https://github.com/isnotnullable/quake2-modern/actions/workflows/build.yml?query=branch%3Amain),
   or [build it yourself](docs/DETAILS.md#building).
2. **Add your game data.** This repository holds source code only; you need
   a copy of Quake 2 that you own. Unzip the build anywhere: on first run it
   finds Quake 2 from Steam or GOG, or asks for the folder. You can also copy
   the build next to the game's `baseq2` folder as before.
3. **Play.** Start `quake2.exe` (`quake2` on macOS and Linux). Pick the
   renderer in the Video menu, and Pure Q2 or Modern and the optional extras
   in Options.

## Documentation

| File | Read it for |
|---|---|
| [README.md](README.md) | This page: what the project is, where it stands, how to get it |
| [docs/DETAILS.md](docs/DETAILS.md) | The guide: building, installing, every feature and its settings, the tools, testing |
| [MODERN_CHANGES.md](MODERN_CHANGES.md) | The living document: scope rule, status and plan, the design notes and measurements behind every change, every cvar, known limitations, project activity, the history by pull request and the per-commit changelog |
| [tools/benchmark](tools/benchmark/README.md) | Timing every renderer on your own PC, and sharing the results |
| [tools/regression](tools/regression/README.md) | The full regression of a Windows build against another: renderer suite with frame hashes, timedemos, gamebench native and bridged, saves, a smoke test |
| [tools/rendertest](tools/rendertest/README.md) | The renderer test suite: 20 demos compared frame by frame across the renderers ([first full run](tools/rendertest/results/2026-12-16-gtx1080ti/report.md)) |
| [tools/scenes](tools/scenes/README.md) | Scripted test scenes for comparing the renderers screenshot to screenshot |
| [tools/upscale-textures](tools/upscale-textures/README.md) | Making the AI-upscaled textures and menu art from your own game files |
| [tools/upscale-cinematics](tools/upscale-cinematics/README.md) | Making the AI-upscaled cinematics from your own game files |
| [tools/subtitles](tools/subtitles/README.md) | Making the subtitles from your own game files |
| [tools/discord-mock](tools/discord-mock/README.md), [tools/portmap-test](tools/portmap-test/README.md) | The tests for the Discord and router code |
| [tools/discord-bot](tools/discord-bot/README.md) | The Discord bot that posts invite links (`/q2 invite`), and how to deploy it |
| [third_party/vulkan](third_party/vulkan/README.md) | The Vulkan headers and their licence |
| [bridge32](https://github.com/isnotnullable/bridge32) | The separate, MIT-licensed x86-32 emulator that runs 32-bit mods in the 64-bit build |

## How it's made

Work happens in pull requests, and each one updates
[MODERN_CHANGES.md](MODERN_CHANGES.md) in the same change, so the status,
plan and changelog are always current. Commits written by an AI model are
authored `isnotnullable (<model> <version>)`, for example
`isnotnullable (Opus 5.5)`, and carry a UTC `Timestamp:` trailer to the
millisecond; a plain `isnotnullable` is a change made by hand. Every commit
is dated in UTC: pull requests are merged with git in UTC rather than GitHub's
merge button, and CI fails on a commit that isn't. CI builds
Windows 64-bit with bridge32 (Visual Studio and MinGW; MinGW's is the release build; a 32-bit MinGW build is kept compiling but not shipped) on
every pull request and macOS on `main`, and runs the Discord and router
tests.

## No support

This is a personal project, shared as-is. Bug reports, feature requests and
pull requests from outside the project are not being accepted. Feel free
to fork it and make your own changes under the terms of the license.

## License

GNU General Public License v2. See [gnu.txt](gnu.txt). Quake 2 is copyright
id Software. Original source: https://github.com/id-Software/Quake-2 (3.19),
with the 3.20 and 3.21 changes from id's December 2001 source release. Builds
that include the Vulkan renderer are distributed under GPL v3, which the
Apache-2.0 Vulkan headers need (see [third_party/vulkan](third_party/vulkan)). No game
data (pak files, videos, music, maps, models) is stored here, and the
AI-upscaled files you make stay on your own PC.
