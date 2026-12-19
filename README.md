# OTG Mouse (Perlin plugin)

Mouse look, click and scroll for Perlin using a USB/OTG mouse.

| Mouse | Action |
| --- | --- |
| Move | Turn the camera |
| Left button (hold) | Attack / break blocks |
| Right button (hold) | Use item / place block |
| Scroll wheel | Change hotbar slot |
| F8 or `/otgmouse` | Turn the plugin on/off (rebindable in controls) |

The cursor is captured only in the world. Chat, inventory, pause and other screens release it automatically. Pressing Escape three times quickly is a host safety that releases every grab; press F8 to capture again.

## Build

Needs Emscripten (or wasi-sdk with `--wasm32`) and the Perlin API repo:

    source /path/to/emsdk/emsdk_env.sh
    /path/to/perlin-api-main/build.sh otg_mouse.cpp build

Copy `build/otg_mouse.wasm` and `build/otg_mouse.json` into the game's mods folder, open the Mods screen and press **Allow & Enable** (it asks for the `control` permission).

## If the camera drifts, spins or doesn't move

Run `/otgmouse debug`. The HUD shows the raw x/y the host sends.
* Small numbers that reset (e.g. 3, -1, 0, 5): leave **Movement reporting** on *Delta*.
* Numbers that grow and stay (a cursor position, e.g. 640, 360): switch to *Absolute* in the plugin's settings.
* Nothing changes at all: the host isn't forwarding OTG mouse motion to plugins; that needs a fix in the Perlin app itself.

Absolute mode stops turning when the cursor reaches a screen edge.
