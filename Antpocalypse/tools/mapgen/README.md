# Antpocalypse map generator

```powershell
python tools\mapgen\build.py
```

Needs Python 3.10+, numpy and Pillow. It reads the game install (default
`D:\SteamLibrary\steamapps\common\CnCRemastered`, change with `--install`) and never writes to it.
No game file is copied into the project. Output goes to `build/map/`, which git ignores:

| File | What |
|---|---|
| `Antpocalypse.mpr` | the map; no `[Digest]`, because the stock editor would save a stale one and the game rejects that |
| `Antpocalypse.tga`, `.json` | lobby preview and sidecar, in the stock editor's format |
| `Antpocalypse.png` | full render with waypoints, for inspection only |
| `Antpocalypse.report.txt` | validator result and the list of fallbacks used |

The exit code is 0 only if validation passed. The same seed gives a byte-identical map (default 1997).

Options: `--seed N`, `--out DIR`, `--name NAME`, `--validate-only`, `--quiet`.
`python tools\mapgen\selftest.py` breaks the built map in several ways and checks that the
validator notices, and measures the learned seam rules against shipped maps held out of training.

## Contents of the map

| Waypoints | Use |
|---|---|
| 0, 1 | player starts (21,71) west and (106,39) north-east |
| 26-41 | ant spawns on the perimeter, clockwise from the north, 17+ cells from both outposts |
| 42-45 | objective sites beside an ant hill (`hill01`): suited to hives |
| 46 | objective site in SCA01EA's walled compound |
| 47-57 | open no-man's-land objective sites |
| 58-61, 62-65 | breach sites N, E, S, W of outpost 0 and of outpost 1 |

SCA01EA's 50x50 terrain, its trees, walls and ore stay at 40,40. Its units, buildings, triggers and
crates are not used. Positions and counts are in `layout.py`.

The only mod data in the map is `[Antpocalypse] Version=1`. Ant stats and weapons come from the DLL,
which applies them before the map's INI, so the validator rejects `[ANT1] [ANT2] [ANT3] [Mandible]
[Super] [TeslaZap]` sections.

## How it works

| File | Role |
|---|---|
| `mix.py` | MIX archives, RSA/Blowfish headers, nested MIXes |
| `codec.py` | LCW, MapPack/OverlayPack, engine-exact INI and SHA-1 digest |
| `tiles.py` | template sizes, land types and art from the `.TEM` files |
| `corpus.py` | the 165 shipped temperate maps |
| `seams.py` | which tiles may touch, and how templates chain |
| `chain.py` | best-first search that grows roads, rivers, cliffs and shores |
| `layout.py`, `generate.py` | the plan, and the generator that carries it out |
| `render.py`, `validate.py`, `build.py` | pictures, checks, command line |

**Seams.** Every pair of neighbouring tiles in the shipped maps is recorded. A pair is legal if at
least two shipped maps contain it, or SCA01EA does, or both tiles are adjacent parts of one
template. All open-water tiles count as one, and so does all clear ground. Map borders are exempt.

**Chains.** A feature grows one whole template at a time, using only relative positions seen in
three or more shipped maps (two for core cliff ends and shores). Each link must be fully legal
before the next is added. Lakes are closed loops filled with water afterwards.

**Fallbacks.** A river, lake or road that finds no legal course is left as open ground. A core
cliff that the 50x50 border cut and that cannot be capped is removed. Each one is listed in the report.

## Engine limits the validator enforces

- File under 131072 bytes (editor and game limit).
- Each pack under 32000 bytes after base64 decoding: the engine's `_staging_buffer` is only that big.
- LCW chunks must survive `LCWStraw`'s in-place decompression.
- Lines up to 127 characters, no `;`, no duplicate keys.
- A wrong `[Digest]` can make a release build refuse the map.
- Terrain objects: 420 at most here, 500 in the engine.
- Overlay is not allowed on the first or last row.

Routes are checked four-connected, with walls and trees as obstacles, both with all bridges intact
and with all bridges destroyed.
