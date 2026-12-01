# 3. Wave, objective and boss director

`Antpoc::AI()` runs once per frame: blasts, economy, heroes, waves, ant orders, breach, objective, drafts, status line.

- **Clock:** timers use the measured frame rate, so seconds are real at any game speed.
- **Start:** Construction Yard, the first ant mission's base, defenses, a small garrison, harvester and Commander.
- **Waves:** lull, spawning, fighting. Size `7 + 2w + w^2/20`, x1.5 in co-op. Ants start at 40% strength and reach full strength at wave 6. At most 55 live ants and 120 waiting. Fights end after 150 s so a stuck ant cannot stall the run.
- **Scaling:** type HP never changes (it would rescale live ants). Effective HP is `1 + 0.06w + 0.002w^2`, through each ant's `ArmorBias`. Fractions of damage are settled by the RNG, so late ants are tough but never immune.
- **Roles:** Warrior, Fire, Scout, Sapper (wave 6+, hunts walls and defenses), Queen (every 5th wave, double size, 8x HP rising to 25x, drops a rare draft). Sapper and Queen are roles on existing ant types, not new types.
- **Walls:** warrior, scout and sapper bites break walls. Ants with no reachable target go for the nearest wall, then the nearest building.
- **Objectives** (every 4-6 min): Evacuation, Tech Relay, Convoy, Hive. All but the Hive are neutral and cannot be hurt until a player unit comes within 8 cells. Then they change hands, the clock starts and ants close in. Unreached for 5 minutes, they lapse.
- **Breach** (wave 6+, every 3-5 min): 15 s warning and ping, then up to 10 ants near a base.
- **Curses** (every 8th wave): vote through the card UI, last 5 waves. A split vote is settled by the RNG.
- **Commander:** Tanya (Allied) or Volkov (Soviet). Returns 60 s after death, once a Construction Yard exists.

Tuning numbers are the enum at the top of `antpoc.cpp` and `DefaultRulesText`.
