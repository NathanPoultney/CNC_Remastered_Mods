# Commando Ops (working title)

An action RPG for Tiberian Dawn Remastered: you are the Commando on a big map you do not own, hunting down the other
side's officers. This folder holds only the **controls test** so far: does shooter-style control work in this engine?

## The controls test

| Input | What it does |
|---|---|
| W A S D | Move. Shift runs. Walls and buildings stop you; you slide along them. |
| Left mouse button (hold) | Fire tracer rounds toward the cursor. Walls, buildings and trees stop shots. |
| F5 | Camera follows the Commando / camera free |
| F6 | Sight: fog (seen ground stays mapped), dark (out of sight goes black), off (the game's own) |
| F7 | Forget the aim calibration |

The game never tells a mod where the cursor is. The overlay reads the cursor's screen position, and the mod assumes
the camera is centred on the Commando. Every click (whose map position the game does send) lines the aim up more
closely, so click around the Commando a few times at the start. The panel in the bottom-left shows how it is doing.

Enemies only fire at you with a clear line of sight. The Commando takes 35% damage and comes back 3 seconds after
dying. Destroying every enemy does not end the match: quit from the menu.

Tuning lives in the map's `[CommandoOps]` section: `Speed`, `RunSpeed` (leptons a frame, 256 to a cell), `Rate`
(frames between shots), `Damage`, `Range`, `Spread`, `Sight` (cells) and `Armour` (percent of damage taken).

## Build and test

```
scripts\build.ps1          the mod DLL (build\Release)
scripts\build_hud.ps1      the overlay, OpsHud.dll
scripts\harness.ps1        the headless test driver
scripts\test.ps1           builds the test DLL and runs every scenario in tools\harness\tests
scripts\deploy.ps1         copies the mod and the test map to Documents\CnCRemastered (close the game first)
```

In the game, turn off other Tiberian Dawn code mods (only one runs at a time), turn on Commando Ops, restart, and
start a Skirmish on **Commando Ops Controls Test** with one AI opponent. Windowed or borderless mode shows the panel.

The source is the Tiberian Dawn source from the Remastered Collection, under GPL version 3 with EA's additional
terms. New code is in `src/TIBERIANDAWN/OPS` and `src/hud`; every change to the stock files is marked `OPS`.
