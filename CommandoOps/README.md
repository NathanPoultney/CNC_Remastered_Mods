# Mercenary: Playground of Tiberium

An action RPG for Tiberian Dawn Remastered: you are the Commando on a big map you do not own, hunting down the other
side's officers. The working folder is still called CommandoOps. This folder holds only the **controls test** so far:
does shooter-style control work in this engine?

## The controls test

| Input | What it does |
|---|---|
| W A S D | Move. Shift runs. Walls and buildings stop you; you slide along them. |
| Left mouse button (hold) | Fire toward the cursor. Tracer rounds fly until they hit something. |
| 1 2 3 4, Q | Pistol, SMG, assault rifle, sniper rifle; Q picks the next one |
| Right mouse button or G | Throw a grenade toward the cursor. It arcs over walls; the further the cursor from the centre, the further it goes. |
| F5 | Camera: follows smoothly (moves only when he nears the screen's edge), follows tightly, free |
| F6 | Sight: line of sight (out of sight goes dark), explored ground stays open, off (the game's own) |
| F7 | Hand the mouse to the game (sidebar, menus) and back. Esc hands it over too; W A S D takes it back. |

W A S D, G, Q and 1-4 are also the game's own hotkeys (Stop, Guard and others). While the Commando has the mouse, the overlay
keeps those keys from the game; with Ctrl or Alt held, or after F7, they reach the game as normal.

The overlay takes the mouse over the battlefield, so holding a button never starts a selection box and the cursor is
always the crosshair. The mouse wheel still zooms. While a fire button is held, the overlay taps the game with quick
clicks at the cursor; the game reports where on the map each lands, and the mod aims there (and swallows the click). If
the game ignores those taps, the mod aims from the window centre instead, which is only right while the camera can
centre on the Commando (not near the map's edges). The panel says which one is in use.

The hotbar along the bottom shows the weapon and its reload, grenades left (4, refilled when the Commando comes back)
and cash. Every enemy killed pays a $100 bounty.

Accuracy falls off with distance: the pistol hits 95% out to the usual infantry range of two cells, down to 55% at its
full range of nine. Sniper rifles barely fall off, machine guns most. Firing on the move costs 15%. Enemy fire at the
Commando follows the same rules. Every ranged enemy reaches further than in the original game: infantry 3.5 times,
vehicles twice and buildings 1.5 times. Enemies only fire with a clear line of sight. The Commando takes 35% damage and
comes back 3 seconds after dying. Destroying every enemy does not end the match: quit from the menu.

Tuning lives in the map's `[CommandoOps]` section: `Speed`, `RunSpeed` (leptons a frame, 256 to a cell), `Rate`
(frames between shots, 15 a second), `Damage`, `Range`, `Spread`, `HitNear`, `HitFar`, `HitMoving` (percent), `Sight`
(cells), `Armour` (percent of damage taken), `Grenades`, `GrenadeRange`, `GrenadeDamage`, `GrenadeRate`, `Cash` and
`Bounty`.

| Gun | Shots a second | Damage | Best accuracy, out to | Worst, at full range | Moving costs |
|---|---|---|---|---|---|
| Pistol | 1 | 30 | 95%, 2 cells | 55%, 9 cells | 15% |
| SMG | 3.75 | 12 | 80%, 1.5 cells | 30%, 7 cells | 8% |
| Assault rifle | 1.9 | 25 | 92%, 3 cells | 60%, 10 cells | 20% |
| Sniper rifle | 0.5 | 110 | 98%, 5 cells | 88%, 12 cells | 45% |

The test map is the largest the game allows (62 by 62 cells inside the border), with the arena in the middle.

## Build and test

```
scripts\build.ps1          the mod DLL (build\Release)
scripts\build_hud.ps1      the overlay, OpsHud.dll
scripts\harness.ps1        the headless test driver
scripts\test.ps1           builds the test DLL and runs every scenario in tools\harness\tests
scripts\deploy.ps1         copies the mod and the test map to Documents\CnCRemastered (close the game first)
```

In the game, turn off other Tiberian Dawn code mods (only one runs at a time), turn on Mercenary: Playground of Tiberium, restart, and
start a Skirmish on **Mercenary: Playground of Tiberium - Controls Test** with one AI opponent. Windowed or borderless mode shows the panel.

The source is the Tiberian Dawn source from the Remastered Collection, under GPL version 3 with EA's additional
terms. New code is in `src/TIBERIANDAWN/OPS` and `src/hud`; every change to the stock files is marked `OPS`.
