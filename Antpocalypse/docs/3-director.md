# 3. Run director

`Antpoc::AI()` runs once per frame. `Pause_Tick()` runs first and holds the simulation still while the overlay shows a choice or the run summary.

- **Clock:** timers use the measured frame rate, so seconds are real at any game speed.
- **Start:** difficulty, then Commander. Without the overlay both are sidebar cards with a 30-second limit. Each player gets a Construction Yard, the first ant mission's base, defenses, a garrison, a harvester and the Commander.
- **Difficulty:** Recruit, Veteran, Nightmare: ant strength and numbers 75/100/130%, XP 80/100/130%.
- **Daily run (solo):** Veteran. `Fate()` keys card draws, wave types, wave mix, objectives and Commander to the UTC date, so they do not depend on what happens on the battlefield. Everything is unlocked and scores go on their own table.
- **Waves:** 30 s before the first, 20 s between. Size `6 + 3w + w^2/20`, x1.5 in co-op. At most 55 live ants and 120 waiting. Ants start at 40% strength and reach full strength at wave 6; after that effective HP is `1 + 0.11w + 0.002w^2` and damage grows 7% a wave.
- **Themed waves** (wave 3+, 60%): Scout Rush, Fire Swarm, Sapper Siege, All Sides, Thick Shells. Chosen during the break and shown in advance.
- **Queens** (every 5th wave): Brood summons scouts, Burrowing resurfaces near a base, Acid hits buildings at range. From wave 20 each has two powers.
- **Sappers** (wave 6+) hunt walls and defenses and take half damage from Tesla.
- **Nests** (wave 4, then every 3 waves): grow every two waves and add ants to each wave until destroyed. Reward: XP and $300 per level.
- **Outposts:** Supply Depot (+4 credits/s), Lookout (reveals, shows wave direction), Ore Works (ore field). Held by standing within 5 cells for 10 s with no ants near; lost the same way. They cannot be hurt.
- **Ruined base:** the mission's base, wrecked and untouchable in the middle of the map. An Engineer takes a building over at half health; it is then an ordinary building and a target.
- **Objectives** (wave 3+, every 4-6 min): Evacuation, Tech Relay, Convoy, Hive. All but the Hive are neutral and cannot be hurt until a player unit comes within 8 cells. Unreached for 5 minutes, they lapse.
- **Breach** (wave 6+): 15 s warning with an arrow and ping.
- **Curses** (every 8th wave): vote, last 5 waves.
- **Commanders:** Tanya, Volkov, Combat Mechanic (unlocked at wave 10). Each has a power on the ` key, or a sidebar card without the overlay.
- **Banked powers:** air strikes, paratroopers, A-bombs, Iron Curtain, Chronoshift and reinforcement drops wait in the Superweapons tab. Drops borrow the sonar slot.
- **Profile:** `%APPDATA%\Antpocalypse\profile.ini` holds the best wave (unlocks) and top five runs per difficulty.
- **End:** when no production building or MCV is left. The overlay holds the match open on the run summary.

Tuning numbers are the enum at the top of `antpoc.cpp` and `DefaultRulesText`.
