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
| Map | 62x62, the largest Tiberian Dawn allows, temperate (grassland), from a generator reworked for its tiles |

Singleplayer only.

### Economy
Tiberium is both the money and the enemy, so the economy is built around that.

| Idea | How it works |
|---|---|
| Purity | Tiberium earns more the denser and more mutated it is. The richest fields are the ones hatching Visceroids and creeping at your base. |
| Contracts | Between blooms, pick one of three short contracts, such as "deliver 3,000 credits of Tiberium in 60 s" or "clear 40 cells near the north tree", each paying cash or a card. |
| Silos that matter | Storage caps the bank. Overflow spills and seeds new Tiberium beside the refinery. |
| Clearing bounties | Burning or scrubbing Tiberium near your base pays a small bounty; clearing a blossom tree's field pays a large one. |
| Investments | Buildings that pay back over time, such as a Tiberium Lab that refines slower but at a higher price. |

### Stock market (optional)
A Market panel on a hotkey, in the same overlay as the cards. Players who never open it lose nothing.

- Buy and sell shares with normal credits. Each trade costs 2%.
- Prices move every few seconds: mostly random, with bigger swings from what happens in the run.
- Prices drift back toward a usual value, and holdings are capped, so no stock is endless money.
- News in the calm phase hints at what the next bloom will move. Rare crashes and booms move everything. Stable stocks pay small dividends.
- The daily run uses the same price movements for everyone. The run summary shows trading profit or loss.

| Company (invented) | Rises when | Falls when |
|---|---|---|
| Verdant Extraction (mining) | Lots of Tiberium on the map; mutations make it richer | Fields are cleared; purity drops |
| Cinder Corp (flamethrowers, Scrubbers) | Blooms start; Tiberium creeps near bases | Long calm phases |
| BioShield Labs (protective gear) | Visceroid numbers rise; corrosive mutation | Visceroids are wiped out |
| Meridian Construction | Contracts completed; rebuilding | Your buildings are lost |
| Blossom Futures (speculative) | Big random jumps, rare booms | Big random jumps, rare crashes |

### Look
The renderer and its shaders are not part of EA's open source release, so there is no post-processing. The DLL does choose the picture and frame for every Tiberium cell and can create the game's own effects, so the plan is:
- A soft green glow under dense fields that slowly brightens and fades: a new see-through sprite of our own, drawn by the game under the crystals. Tiberium textures stay unchanged. Needs testing in the game, as the game may not accept new sprites from a mod.
- The game's light and particle effects over dense fields and at blossom trees before they burst
- Colours per mutation on Visceroids and effects

Cycling the Tiberium growth frames was tried and dropped: it looked like crystals popping in and out, not a glow.

### Phases
1. Tiberian Dawn source building unchanged, with the test harness. **Build done**: the DLL has the game's 43 exports.
2. Spread, hazards and Visceroids with no upgrades, to find out whether fighting the map is fun. Try the glow sprite here. **In progress.**
3. XP, cards, Commander and panel. **In progress.**
4. Economy: purity, contracts, silos, clearing bounties and investments.
5. Stock market.
6. Mutations, map generator, Workshop and website.

### Progress
- Phase 1 done: the DLL builds with the game's 43 exports and no build paths inside, and the test harness runs it headless.
- Phase 2, in the harness: blooms from blossom trees, spread that creeps toward your buildings, and Visceroids from dense fields. Still to do: the glow sprite and trying it in the game.
- Phase 3, in the harness: XP from Visceroid kills and cleared Tiberium; 14 upgrade cards on the overlay with reroll and banish, the game paused while you choose; the Commando as Commander, returning a minute after he falls, with Scorch on the ` key; and the panel showing the bloom, Visceroids, countdown, direction and Tiberium coverage.
- The overlay is a copy of Antpocalypse's with Tiberian Dawn colours: dark field-green metal, Tiberium-green trim and amber headings.
- Not yet: save and load of the run, card pictures, tuning, and anything tried in the game.

## Build

    scripts/build.ps1          release DLL (build/Release/TiberianDawn.dll)
    scripts/build.ps1 -Test    test build
    scripts/build_hud.ps1      overlay (build/Release/BloomHud.dll) and preview tool
    scripts/harness.ps1        test driver
    scripts/make_testmap.py    test map, from a stock community map in your install
    scripts/test.ps1           every scenario

Needs the same tools as Antpocalypse: Visual Studio 2022 with the v142 x86 toolset and Windows SDK 10.0.22621.

## License

A modified version of EA's Tiberian Dawn source, under GPL version 3 with EA's additional terms: see `src/TIBERIANDAWN/License.txt`. The git history shows what changed.
