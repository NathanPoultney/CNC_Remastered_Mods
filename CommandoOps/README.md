# Mercenary: Playground of Tiberium

An action RPG for Tiberian Dawn Remastered: you are the Commando on a big map you do not own, hunting down the other
side's officers. The working folder is still called CommandoOps. There are two maps: **the war** (the game itself) and
the **controls test** (an arena for trying the controls).

## The war

Map: **Mercenary: Playground of Tiberium**. GDI holds a base in the south-west, Nod one in the north-east. Between them:
a fishing village, a farmstead, an oil town, a crossroads with a hospital, a Tiberium field, mission ruins, a Nod bio
lab and an outpost for each side. GDI and Nod fight each other; patrols leave both bases every 45 seconds.

At the start a menu asks which side you fight for (1 GDI, 2 Nod). You arrive in that base with a pistol and $1500. The
other side has five officers spread over the map (ordinary soldiers with a red flag over them), each with bodyguards and sometimes a vehicle, and a general in their
base. Names and ranks are new every match. Kill all of them to win.

| Key | What it does |
|---|---|
| E | Use what is next to you: a shop, an informant, a vehicle. In a vehicle: get out (a helicopter lands first). |
| Hold E | Next to an enemy vehicle for two seconds: hijack it. Its driver is thrown out. |
| T | Ready the next air support in stock (again for the next kind); the next left click calls it in there. |
| H | The hit list: every enemy officer, dead or alive, where the known ones are, and how far. Pick one to mark him on the radar. |
| 1-8 or a click | Pick a row in an open menu. E or Esc closes it. |

Your side's buildings are shops: walk up to one and press E.

| Building | Sells |
|---|---|
| Barracks / Hand of Nod | SMG $500, assault rifle $1000, sniper rifle $1800, grenades, body armour (soaks half of each hit), medkit |
| Weapons factory / Airstrip | GDI: Hum-vee, APC, medium tank, rocket launcher, mammoth tank. Nod: buggy, recon bike, light tank, flame tank, artillery, stealth tank |
| Helipad | Orca (GDI) or Apache (Nod), Chinook |
| Communications centre | Contracts, and air support: artillery barrage, A-10 napalm, carpet bombing, the ion cannon (GDI) or a nuke (Nod) |
| Hospital (any but the enemy's) | Free healing |

Contracts pay on completion; you can hold three. They ask you to kill a named officer, destroy an enemy structure, or
wipe out a squad. The contracts list (top left) gives each target's distance and direction, and the radar pings them.
Informants in the villages sell tips on where an officer is hiding, and offer contracts too.

Vehicles: own, allied and civilian ones are entered with E; enemy ones are hijacked. W A S D drives in screen
directions; the mouse aims the gun (left button the main weapon, right button or G the second one), with each
weapon's own range, rate and accuracy. Tanks run soldiers over. Helicopters climb when entered, fly over everything,
see further, and land with E. If the ride is destroyed the Commando crawls out hurt. A vehicle that hits the Commando
knocks him aside instead of squashing him.

Air support you call in plays in slow motion for a moment as it lands.

## The controls test

| Input | What it does |
|---|---|
| W A S D | Move. Shift runs. Walls and buildings stop you; you slide along them. |
| Left mouse button (hold) | Fire toward the cursor. Tracer rounds fly until they hit something. |
| 1 2 3 4, Q | Pistol, SMG, assault rifle, sniper rifle; Q picks the next one |
| Right mouse button or G | Throw a grenade toward the cursor. It arcs over walls; the further the cursor from the centre, the further it goes. |
| F5 | Camera: follows smoothly (eases after him and looks a little ahead; `CameraLerp`, `CameraLead`, `CameraBox` tune it), follows tightly, free |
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
Commando follows the same rules. Every ranged enemy reaches further than in the original game: infantry 3.5 times (flamethrowers and chem troopers keep their own reach),
vehicles twice and buildings 1.5 times. Enemies only fire with a clear line of sight. The Commando takes 35% damage, gets back
2 health a second (`Regen`), and comes back 3 seconds after dying. Destroying every enemy does not end the match: quit from the menu.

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

Extra tuning for the war map (`[CommandoOps]`): `Officers`, `PatrolEvery` (frames), `PatrolCap`, `SlowMo` (how many
times slower). Its places are listed in `[OpsAreas]` and everything on it in `[OpsObjects]`, both written by
`tools\mapgen\make_war_map.py`.

## Build and test

```
scripts\build.ps1          the mod DLL (build\Release)
scripts\build_hud.ps1      the overlay, OpsHud.dll
scripts\harness.ps1        the headless test driver
scripts\test.ps1           builds the test DLL and runs every scenario in tools\harness\tests
scripts\deploy.ps1         copies the mod and both maps to Documents\CnCRemastered (close the game first)
```

In the game, turn off other Tiberian Dawn code mods (only one runs at a time), turn on Mercenary: Playground of Tiberium, restart, and
start a Skirmish on **Mercenary: Playground of Tiberium** (or the **Controls Test**) with one AI opponent. Windowed or borderless mode shows the panel.

The source is the Tiberian Dawn source from the Remastered Collection, under GPL version 3 with EA's additional
terms. New code is in `src/TIBERIANDAWN/OPS` and `src/hud`; every change to the stock files is marked `OPS`.
