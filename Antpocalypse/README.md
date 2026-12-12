# Antpocalypse: Endless Survival

**EA has not endorsed and does not support this product.**

A wave survival roguelike inspired by Vampire Survivors, for Red Alert in the Command & Conquer Remastered Collection. Hold a base against endless waves of giant ants, level up, and draft upgrades that change how you fight.

Version 1.5, available now. An unofficial, free fan-made mod.

> **Two-player LAN co-op is experimental.** Everything should work, but it needs more testing.

Feedback and bug reports are welcome on the [5 Years Now Discord server](https://discord.gg/URsQvAdYRN).

## Download

From the [releases page](https://github.com/NathanPoultney/CNC_Remastered_Mods/releases) (mod and both maps in one zip), or the Steam Workshop: [mod](https://steamcommunity.com/sharedfiles/filedetails/?id=3848962834), [map](https://steamcommunity.com/sharedfiles/filedetails/?id=3848960047) and [Fortress map](https://steamcommunity.com/sharedfiles/filedetails/?id=3854712995).

## Features

- **Solo skirmish**, with both tech trees, or two-player LAN co-op
- **Three difficulties** and a **daily run** with the same cards and waves for everyone
- **Three Commanders**, each with a power: Tanya, Volkov and the Combat Mechanic
- **58 upgrade cards**, eight of them combos that need two other cards, with reroll and banish
- **Banked powers**: air strikes, paratroopers, A-bombs and reinforcements you save for later in the Superweapons tab
- **Themed waves** shown in advance, and a Queen with her own power every fifth wave
- **Fire Ants** that shoot down aircraft, though a quarter of those shots miss
- **Defence levels**: select one Pillbox, Turret, Flame Tower, Tesla Coil, AA Gun or SAM Site and raise it to level 2 (+50% attack speed) and level 3 (+50% damage)
- Ants **leave harvesters alone**
- **Nests** that grow, keep guards, send out ants and raid your base until you destroy them, **outposts** to hold, and a **ruined base** to retake with Engineers
- **Side objectives**, tunnel breaches and optional curses
- **Run summary, best scores and unlocks** that carry over between runs

## Controls

| Input | Action |
|---|---|
| 1-4 or click | Choose a card |
| R | Reroll the cards on offer |
| ` (left of 1) | Use your Commander's power |
| Hover an upgrade icon | Name and description |
| Enter | Continue past the mission objective, or close the run summary |
| Select one defence | Its level shop opens under the status panel (co-op: an Upgrade Defence card) |

The overlay is solo only and needs windowed or borderless mode. In co-op, cards and powers are on the infantry tab.

## What is here

| Folder | Contents |
|---|---|
| `src/REDALERT` | EA's released Red Alert source with small hooks; the mod is in `src/REDALERT/ANTPOC` |
| `src/hud` | Overlay DLL: cards, status panel, alerts, run summary |
| `tools/mapgen` | Map generator and validator |
| `tools/harness` | Headless test driver and scenarios |
| `scripts` | Build, test, package and deploy |
| `docs` | Source map, design, and Workshop checklist |

No game files are included. The map, cameo pictures and XML are generated from your own installed copy of the game.

## Build

Needs Windows, Visual Studio 2022 with the v142 x86 toolset and Windows SDK 10.0.22621, Python 3 with Pillow, and the Remastered Collection. The game's path is set in `scripts/run.ps1`, `scripts/make_mod.py` and `tools/mapgen`.

    scripts/build.ps1        mod DLL
    scripts/build_hud.ps1    overlay DLL
    scripts/harness.ps1      test driver
    scripts/test.ps1         every scenario
    scripts/deploy.ps1       copy to the game's local mod and map folders
    scripts/workshop.ps1     fill the Steam Workshop uploader's folder
    scripts/release.py       zip the mod and map for a GitHub release

The map is built by `tools/mapgen` (see its README). `python tools/mapgen/build.py --fortress` builds the second one, Antpocalypse Fortress: one gate in a cliff line across the map. The mod knows it by waypoints 66 to 68 (the gate's two ends and the ruined base) and walks ants to the gate. The test scenarios also need a stand-in map: extract an installed Workshop map with `tools/meg_extract.py` into `build/testmaps`, then run `tools/harness/make_testmap.py`.

Scores and unlocks are kept in `%APPDATA%\Antpocalypse`.

## License

This is a modified version of EA's Red Alert source, changed from December 2026 by the authors of this mod. It is not the original program. The git history and `docs/1-source-map.md` show what changed.

GPL version 3 with EA's additional terms: see [LICENSE.md](LICENSE.md), taken from EA's [CnC_Remastered_Collection](https://github.com/electronicarts/CnC_Remastered_Collection). `src/REDALERT` is copyright 2020 Electronic Arts Inc. Command & Conquer and Red Alert are trademarks of Electronic Arts Inc.
