# Tiberium Bloom

**EA has not endorsed and does not support this product.**

A singleplayer survival roguelike for Tiberian Dawn in the Command & Conquer Remastered Collection, where the map itself is the enemy. Tiberium spreads from blossom trees, mutates and spawns Visceroids. Harvest it to fund the fight, but every field left alone grows toward your base.

In development: nothing is playable yet.

## Plan

### Core loop
| Phase | What happens |
|---|---|
| Calm (30 s) | Build and harvest. The panel shows where the next bloom will start. |
| Bloom | One to three blossom trees burst. Tiberium spreads fast, and dense cells spawn Visceroids. |
| Mutation | Every few blooms the Tiberium gains a trait: corrosive (hurts buildings it touches), volatile (explodes when shot) or creeping (spreads faster toward buildings). |
| End | Tiberium covers your Construction Yard, or nothing is left to build with. Score is blooms survived and Tiberium cleared. |

### Systems
| System | How |
|---|---|
| Spread | Our own rate and direction on top of the stock growth lists in `MAP.CPP`, biased toward player buildings during a bloom |
| Hazards | Damage over time to infantry, and to buildings once Tiberium is corrosive |
| Visceroids | `UNIT_VICE` on `HOUSE_JP`, spawned from dense cells, scaling with each bloom like Antpocalypse's ants |
| Clearing | Flamethrowers, a Scrubber vehicle and cards that burn or freeze fields |
| Progression | XP, upgrade cards with reroll and banish, and a Commander with a power, carried over from Antpocalypse |
| Panel | Bloom countdown and direction, map coverage, current mutation |
| Map | 62x62, the largest Tiberian Dawn allows, from a generator reworked for its tiles |

Singleplayer only.

### Look
The renderer and its shaders are not part of EA's open source release, so there is no post-processing. The DLL does choose the picture and frame for every Tiberium cell and can create the game's own effects, so the plan is:
- Fields that pulse by cycling the stock Tiberium frames in a slow wave
- The game's light and particle effects over dense fields and at blossom trees before they burst
- Colours per mutation on Visceroids and effects

No textures are replaced.

### Phases
1. Tiberian Dawn source building unchanged, with the test harness. **Build done**: the DLL has the game's 43 exports.
2. Spread, hazards and Visceroids with no upgrades, to find out whether fighting the map is fun. Try the pulsing fields here.
3. XP, cards, Commander and panel.
4. Mutations, map generator, Workshop and website.

### Still to do from phase 1
- The harness is written for Red Alert and needs porting.
- The DLL still contains the build folder's path in 3 places; Antpocalypse's packaging refuses that, so it must be removed before anything ships.

## Build

    scripts/build.ps1          release DLL (build/Release/TiberianDawn.dll)
    scripts/build.ps1 -Test    test build

Needs the same tools as Antpocalypse: Visual Studio 2022 with the v142 x86 toolset and Windows SDK 10.0.22621.

## License

A modified version of EA's Tiberian Dawn source, under GPL version 3 with EA's additional terms: see `src/TIBERIANDAWN/License.txt`. The git history shows what changed.
