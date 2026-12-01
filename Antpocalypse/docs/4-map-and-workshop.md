# 4. Map, INI and Workshop checklist

## In the map
- `[Map]` X=1 Y=1 Width=126 Height=126 (the engine maximum), TEMPERATE
- `[Antpocalypse]` `Version=1` (turns the mod on)
- Waypoints 0-1 player starts (nothing else in 0-25), 26-41 ant spawns, 42-57 objectives, 58-65 breach sites
- Ore mines (`MINE`), ore, terrain, bridges
- No `[Digest]`: the stock editor keeps a stale one when it saves, and the DLL rejects that. No `SoloMission=0`: the editor cannot read it
- Optional overrides: any rules section, e.g. `[ANT1]`

## In C++
Ant, hero and weapon stats; Construction Yards and Commanders; alliances; hostility of `HOUSE_BAD`; win/loss; waves; cards.

## In the mod folder
`ccmod.json`, `Data/RedAlert.dll`, `Data/AntpocHud.dll`, `Data/HUD/*.BMP` and `Data/XML/OBJECTS/UNITS/RABUILDABLES.XML` (the last two are generated from your install by `make_mod.py`).

The overlay needs the game in windowed or borderless mode: exclusive fullscreen can hide it.

## Build and test
    scripts/build.ps1          release DLL
    scripts/build_hud.ps1      overlay DLL and preview tool
    scripts/harness.ps1        test driver
    scripts/test.ps1           every scenario
    scripts/deploy.ps1         copy to the local mod and map folders

## Workshop
1. Two items, each linking to the other: the mod (3848962834) and the map (3848960047).
2. Online play refuses mods; LAN works and both players need the same mods enabled.
3. The RA source is GPLv3 with extra EA terms: publish this source with the DLL.
4. `RABUILDABLES.XML` and the HUD pictures come from EA files. Check you are happy to ship it, or drop it and use the hotkeys.
5. Set `version_low` higher on each update.
6. Texts and preview are in `workshop/`. `scripts/workshop.ps1 -Uploader <folder> -MapUrl <link>` fills the item made with the uploader's Create Item button; run it again before each update.
7. The map editor rewrites the map on save. Check that `[Antpocalypse]` is still in it before publishing.

The overlay writes why it showed or hid to `%APPDATA%\Antpocalypse\hud.log`.

Two-player LAN co-op is experimental: it should work, but has so far only been tested headless.

## Check in the game (cannot be tested headless)
1. The mod appears under Mods and the DLL loads.
2. Skirmish starts with no AI opponent. If not, add one: it is removed at start.
3. Ants show in HD art, move and bite; the Queen is large.
4. "Wave N" and status messages appear as text.
5. Upgrade cards appear in the sidebar, with icon and name, and one click picks.
6. Wave 10+ stays smooth and units never vanish (object buffer).
7. LAN with two players.
