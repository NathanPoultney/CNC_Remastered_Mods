# Tiberium Bloom

**EA has not endorsed and does not support this product.**

A singleplayer survival roguelike for Tiberian Dawn in the Command & Conquer Remastered Collection, where the map itself is the enemy. Tiberium spreads from blossom trees, mutates and spawns Visceroids. Harvest it to fund the fight, but every field left alone grows toward your base.

Version 1.2, on the Steam Workshop ([mod](https://steamcommunity.com/sharedfiles/filedetails/?id=3850480419), [map](https://steamcommunity.com/sharedfiles/filedetails/?id=3850479632) and [Fortress map](https://steamcommunity.com/sharedfiles/filedetails/?id=3854713045)) and the [releases page](https://github.com/NathanPoultney/CNC_Remastered_Mods/releases). More on the [mod page](https://5yearsnow.com/mods/command-and-conquer-remastered/tiberium-bloom/).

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
| Visceroids | `UNIT_VICE` on `HOUSE_JP`, spawned from dense cells, scaling with each bloom like Antpocalypse's ants. They ignore harvesters completely: never targeted, never hurt by their attacks or by Volatile death blasts (`Bloom::Ignores`). Tiberium still hurts as normal. |
| Clearing | Flamethrowers, a Scrubber vehicle and cards that burn or freeze fields |
| Progression | XP, upgrade cards with reroll and banish, and a Commander with a power, carried over from Antpocalypse |
| Panel | Bloom countdown and direction, map coverage, current mutation |
| Map | 62x62, the largest Tiberian Dawn allows, temperate (grassland). `tools/mapgen/make_map.py` makes it: a clear middle for the base, one small field next to it for the first harvests (it never blooms), 12 blossom trees in a ring 21 to 27 cells out with a Tiberium field each, and scattered trees. |
| Fortress map | `make_map.py --fortress`: a cliff line across the map with one gate four cells wide, the base above it and all 12 trees below. The mod knows the map by its gate waypoints (24 and 25). Tiberium and Visceroids head for the gate, then the base. The two fields at the back never spread or hatch, and spores can't clear the cliffs. Its cliffs and roads are laid by `tools/mapgen/fortress_terrain.py`. |

Singleplayer only.

### Start of a run
Play as GDI or Nod, picked in the lobby. The MCV becomes a small base for that side, always in the middle of the map:

| | GDI | Nod |
|---|---|---|
| Buildings | Construction Yard, 2 Power Plants, Barracks, Refinery and Harvester | Construction Yard, 2 Power Plants, Hand of Nod, Refinery and Harvester |
| Defences | 2 Guard Towers | 2 Turrets |
| Units | 4 Minigunners, a Medium Tank | 3 Minigunners, 2 Flamethrowers, a Light Tank |

The AI opponent the Skirmish lobby asks for is removed at the start, and so are the units from its starting units setting, so every run starts the same.

A run opens with a MISSION OBJECTIVE screen that explains the goal: Tiberium blooms from blossom trees toward your base, Visceroids hatch from dense fields, survive as many blooms as you can, and you lose when your base is destroyed. Continue (Enter, 1 or a click) leads to the difficulty screen (Recruit, Veteran, Nightmare or Daily Run), then players pick an economy. The game is paused on every screen. The screens wait for the overlay to appear; without it after 20 seconds, a run starts on Veteran with Original Economy and no briefing.

| Choice | What it is |
|---|---|
| Original Economy | Refineries and silos work as they always have. |
| Complex Economy | Adds the refinery and silo mechanics below. |

Both keep the economy upgrade cards and the stock market.

The Daily Run is Veteran with blooms and upgrade cards set by the date, so everyone plays the same run that day. The director has its own random numbers for this, separate from the game's.

Visceroids start weak and toughen with each bloom: in bloom 1 they take 2.2 times the damage and deal half, reaching normal strength by bloom 5, and keep getting tougher after bloom 7.

### Complex Economy
| Mechanic | How it works |
|---|---|
| Purity | Each harvester load is graded by how dense the Tiberium it lifted was: 70% for the thinnest up to 125% for the densest. |
| Refinery heat | Every unload heats the refinery. Past 100% it overheats and pays half until it cools under 40%. Two full loads close together are enough, so spreading harvesters across refineries pays. |
| Refinery upgrades | One per refinery, bought on the overlay with the refinery selected: Coolant Loop (cools twice as fast), Purifier (low-grade loads sell as standard) or Storage Tanks (+1000 storage). |
| Silo upgrades | One per silo: Reinforced (takes half damage) or Pressurised (+50% storage, bursts into Tiberium if destroyed). |
| Silo network | Each silo next to another holds 10% more, for up to two neighbours. |
| Overflow | Credits that do not fit spill back onto the ground as Tiberium around the refinery. |

### Economy for everyone
| Idea | How it works |
|---|---|
| Contracts | Between blooms, pick one of three short contracts, such as "deliver 3,000 credits of Tiberium in 60 s" or "clear 40 cells near the north tree", each paying cash or a card. |
| Clearing bounties | Burning or scrubbing Tiberium near your base pays a small bounty; clearing a blossom tree's field pays a large one. |
| Investments | Buildings that pay back over time, such as a Tiberium Lab that refines slower but at a higher price. |
| Economy cards | Cards like War Chest and Visceroid Bounty, as in Antpocalypse. |

### Walls
Walling the base off is not a safe answer. Spreading Tiberium that is blocked by a wall facing the base eats into it: sandbags give way quickly, concrete holds out longer, nothing lasts forever. From the second bloom, dense fields also throw a spore every 10 seconds up to 4 cells further toward the base, which can land behind a wall.

### Side missions
Like Antpocalypse's objectives, one at a time between blooms, each waiting safely until your units arrive:

| Mission | What you do |
|---|---|
| Evacuation | Civilians in a village being overrun; bring them back to your base. |
| Rescue | A stranded team inside a growing field; reach them before it closes in. |
| Sample run | An Engineer takes a sample from a mutated field and brings it home, for a rare card. |
| Hold the lab | Keep a research station standing through a bloom. |
| Clear the road | Clear Tiberium off a road so a supply convoy can reach you. |

### Stock market (optional)
A STOCK MARKET bar at the left of the screen, under the game's messages; click it to open or close the market. It lists each company's price, your shares, what you paid on average, what they are worth now and the gain or loss, with totals for the whole portfolio. SELL ALL sells every share of a company at once. VIEW GRAPH opens a line graph of the last six minutes of prices; the coloured buttons above it switch each company's line on or off. Players who never open it lose nothing.

- Buy and sell in lots of 10 shares with normal credits. Prices start in the hundreds, so a trade is worth thousands. Each trade costs 2%. At most 100 shares of one company.
- Every 3 seconds each price moves partly at random and partly toward what the company is worth right now.
- Now and then a rumour appears, and 20 seconds later the crash (-45%) or boom (+60%) it hinted at.
- When a bloom ends, Verdant pays $15 and Meridian $10 a share. The run summary shows the profit or loss.
- The market has its own random numbers, so trading never changes the blooms or cards, and a Daily Run's market is the same for everyone.

| Company (invented) | Worth more when |
|---|---|
| Verdant Extraction (mining) | More of the map is Tiberium |
| Cinder Corp (flamethrowers) | Many Visceroids are about |
| BioShield Labs (research) | The Tiberium has mutated |
| Meridian Construction | Between blooms, and the more buildings you have |
| Blossom Futures (speculative) | Each bloom; big random swings |

### Defence levels

Every defence (Guard Tower, Advanced Guard Tower, Obelisk of Light, Gun Turret, SAM Site) is built at level 1. Select one to raise it, one building at a time, in either economy:

- Level 2, for half the building's price: +50% attack speed.
- Level 3, for three quarters of its price: +50% damage as well.

The panel under the strip shows the level, and hovering the upgrade line shows a tooltip with the level now and what the next one adds.

## Look
Tiberium is drawn exactly as in the stock game. The renderer and its shaders are not part of EA's open source release, so there is no post-processing. A glow sprite under dense fields and cycling the growth frames were both considered and dropped.

### Phases
1. Tiberian Dawn source building unchanged, with the test harness. **Done.**
2. Spread, hazards and Visceroids. **Done.**
3. XP, cards, Commander and panel. **Done.**
4. Economy: difficulty and economy choice, Complex Economy, walls, contracts, clearing bounties and investments. **Done.**
5. Stock market. **Done.**
6. Side missions. **Done.**
7. Mutations and map generator **done**; run summary, best scores and saved games **done**. Workshop, GitHub release and website **done**.

### Progress
- Phase 1 done: the DLL builds with the game's 43 exports and no build paths inside, and the test harness runs it headless.
- Working in the harness: blooms, creeping spread, Visceroids, XP, 48 upgrade cards (stat boosts, Commander upgrades, self-repair, income, unit drops, one-shot Ion Cannon, Nuclear Strike, Airstrike and Defoliant Run, a second Commando, tamed Visceroids, Bloom Forecast, Firebreak, Mutation Insurance and the Chain Reaction combo) with reroll and banish, the Commando and Scorch, the panel, the mission objective, difficulty and economy screens, all of Complex Economy, and walls being eaten and jumped by spores.
- The overlay is a copy of Antpocalypse's with Tiberian Dawn colours (dark field-green metal, Tiberium-green trim, amber headings) and a clickable shop for the selected refinery or silo.
- Card pictures are Tiberian Dawn build icons cut from your install by `scripts/make_icons.py` when the mod is installed.
- Also working: mutations, clearing bounties, contracts, bonds and the Research Lab, the stock market, the five side missions, rare-only drafts, the run summary with best scores per difficulty (and per day for Daily Runs) in `%APPDATA%\TiberiumBloom\profile.ini`, and the run carried inside saved games.
- Not yet: tuning from play.

## Build

    scripts/build.ps1          release DLL (build/Release/TiberianDawn.dll)
    scripts/build.ps1 -Test    test build
    scripts/build_hud.ps1      overlay (build/Release/BloomHud.dll) and preview tool
    scripts/harness.ps1        test driver
    scripts/make_testmap.py    harness test map, from a stock community map in your install
    tools/mapgen/make_map.py   the game map
    scripts/make_icons.py      card pictures, from your install
    scripts/deploy.ps1         install the mod and map in the game
    scripts/make_mod.py        assemble build/mod/TiberiumBloom
    scripts/release.py         zip the mod and map for a GitHub release
    scripts/workshop.ps1       fill the Steam Workshop uploader's folder
    workshop/make_art.py       the Workshop preview and website banner
    scripts/test.ps1           every scenario

Needs the same tools as Antpocalypse: Visual Studio 2022 with the v142 x86 toolset and Windows SDK 10.0.22621.

## License

A modified version of EA's Tiberian Dawn source, under GPL version 3 with EA's additional terms: see [LICENSE.md](LICENSE.md). The git history shows what changed.
