"""The Fortress map: a cliff line right across the map, with one gate in it. The bases stand north of it."""

DEFAULT_SEED = 1997
CORE = (0, 0, 0, 0)             # no shipped terrain in this one
LINE_Y = 42                     # the gate's row, a third of the way down
LINE_SWAY = 4                   # how far the cliffs may wander from it
GATE = (62, 65)                 # first and last open column
NORTH = (1, 1, 126, 46)         # the fortress side, kept free of sites and spawns

# Start bases: x, y, w, h. Two players share the high ground and the gate.
OUTPOSTS = ((32, 12, 27, 24), (72, 12, 27, 24))
STARTS = ((44, 22), (84, 22))

LAKES = ((22, 96, 10, 8, None), (104, 88, 9, 8, None))
RUINS = (65, 86)                # centre of the wrecked base
RUINS_RECT = (55, 78, 22, 19)

ROADS = (((64, 49), (64, 76)), ((64, 99), (70, 130)), ((46, 64), (-3, 70)), ((82, 62), (130, 66)))

OUTPOST_MINES = ((20, 14), (22, 31), (108, 14), (106, 31), (65, 9))
WILD_MINES = 7
ORE_CELLS = (34, 48)
CLIFF_RUNS = 12
TREE_TARGET = 300
MAX_TERRAIN = 420
SPAWN_MIN_Y = 62                # ants come in from the west, east and south edges below this row
