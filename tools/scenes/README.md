# Test scenes

Scripted, repeatable scenes for comparing the renderers (software with
`sw_texfilter 1`, OpenGL, Vulkan). Each `.cfg` loads a map, puts the camera
at a fixed spot, sets up the effect, takes a `screenshot` and quits. Frames
are a fixed 16 ms (`fixedtime 16`), so effects are caught at the same moment
in every renderer.

| Scene | What it shows |
|---|---|
| `glass` | base1's window panel up close (translucent glass with a scaled texture) |
| `water` | water surface from above (base2) |
| `underwater` | under the water, looking up (warp and tint) |
| `quad` | quad damage: blue tint |
| `invuln` | invulnerability: yellow tint |
| `damage` | pain flash and blood (`hurt 40`) |
| `railgun` | a railgun shot (trail and impact) |
| `rocket` | a rocket: trail, smoke and explosion |

Commands they use (single player cheats, or `+set cheats 1` in deathmatch):

* `setviewpos x y z [pitch yaw [roll]]` puts the eye there. `viewpos` prints
  the current spot as a `setviewpos` line.
* `hurt [damage]` damages you (never below 1 health), with the blood in view.
* `waitready` holds the script until the map is loaded and the player is in
  it, so the waits after it don't run out during loading.
* `wait N` waits N frames (plain `wait` is still one frame). Frames are
  counted once each, however often the command buffer runs in a frame.

On Linux, `run-scenes.sh <game dir> <out dir> [soft gl vk]` renders all of
them headless under Xvfb. On Windows, run a scene with
`quake2 +set vid_ref soft +exec scenes/glass.cfg` after copying the `.cfg`
files to `baseq2/scenes/`. Add `+set test_background 2` to keep the window
hidden.
