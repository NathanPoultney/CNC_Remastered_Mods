# 2. Solo/co-op, XP and draft

State is one plain struct, `RunState` in `antpoc.cpp`: no pointers, saved as a block.

- **Mode:** one human = solo, two = co-op, fixed at match start. A filler AI, if the lobby forces one, is emptied and ignored.
- **Solo:** both tech trees, +25% starting credits, 30% lower XP thresholds, solo cards replace co-op cards.
- **XP:** shared. Next level costs `100 + 40*L + 8*L^2`. Every living player gets a draft per level; extra levels queue.
- **Draft:** three distinct cards, weighted by rarity, rolled with `Random_Pick`. An offer stays until picked.
- **Overlay (solo):** `AntpocHud.dll` draws the cards in the middle of the screen, the XP bar, wave info, nests and owned upgrades. It always stays above the game, and hides only where another program covers the game. The simulation stands still until a card is picked (`Pause_Tick`). `[Antpocalypse] Overlay=no` turns it off.
- **Cards in the sidebar (co-op, or no overlay):** synthetic entries with `BuildableID = 200 + card`. They are not real unit types, so they use no factory or type slot. The server checks the click against that player's open offer; stale clicks do nothing.
- **Cost:** $1, waived at $0.
- **Reroll** costs $300, then $300 more each time for the same offer. **Banish** ($750, overlay only) removes a card for the run.
- **Combos** need two other cards: see `Combos[]`. **Unlocks** need a wave reached in any run: see `Unlocks[]`.

## No lockstep
One DLL instance on the host runs the simulation and clients receive state, so there is nothing to desync. Gameplay randomness still uses `Scen.RandomNumber`: the harness gives identical state for identical seeds.

Cards are defined in the `Cards[]` table in `antpoc.cpp`. To add one: enum value, table row, `Apply_Card` case, icon in `scripts/make_mod.py`.
