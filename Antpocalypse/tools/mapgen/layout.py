"""Where things go. All coordinates are cells on the 128x128 grid; the playable map is 1..126."""

DEFAULT_SEED = 1997
CORE = (40, 40, 50, 50)         # SCA01EA's playable rectangle, kept in place

# Player outposts: x, y, w, h. P1 sits west behind the west river, P2 north-east behind the
# east river, so each has a wet flank and the core lies between them.
OUTPOSTS = ((9, 60, 25, 24), (94, 28, 25, 23))
STARTS = ((21, 71), (106, 39))

# Lakes: centre, wanted shoreline radii, outpost index (None = no-man's-land).
LAKES = ((17, 99, 9, 8, 0), (106, 15, 10, 7, 1), (58, 109, 9, 7, None))

# The kind is a first choice; other kinds in ALTERNATIVES are tried when it will not fit.
# A crossing is laid first, then chained to the core's cut-off river and on to the map edge.
# name, core river cells, crossing kind, wanted position, edge target, edge side
RIVERS = (
    ("west", ((40, 52), (40, 53)), "ford2", (21, 51), (-3, 52), "w"),
    ("north", ((75, 40), (76, 40)), "ford1", (74, 20), (75, -3), "n"),
    ("southeast", ((89, 76), (89, 77)), "bridge2", (104, 77), (130, 79), "e"),
)

ALTERNATIVES = {"bridge2": ("bridge1", "ford2"), "bridge1": ("bridge2", "ford2")}

# Crossing ports: cells (relative) that must be continued by a river or a road.
PORTS = {
    "ford1": {"n": ("river", (1, 0), (2, 0)), "s": ("river", (1, 2), (2, 2)),
              "w": ("road", (0, 1)), "e": ("road", (2, 1))},
    "ford2": {"w": ("river", (0, 0), (0, 1)), "e": ("river", (2, 0), (2, 1)),
              "n": ("road", (1, 0)), "s": ("road", (1, 2))},
    "bridge1": {"w": ("river", (0, 0), (0, 1)), "e": ("river", (4, 1), (4, 2)),
                "n": ("road", (4, -1)), "s": ("road", (0, 2))},
    "bridge2": {"w": ("river", (0, 1), (0, 2)), "e": ("river", (4, -1), (4, 0)),
                "n": ("road", (0, -1)), "s": ("road", (4, 3))},
}

# Roads out of the core: name, core cells, target, edge side or outpost index
CORE_ROADS = (
    ("core north", ((48, 40),), (47, -3), "n"),
    ("core north-east", ((89, 40),), (97, 40), 1),
    ("core south-west", ((40, 89), (41, 89)), (25, 82), 0),
    ("core south", ((77, 89),), (77, 130), "s"),
)
# Roads out of crossings: river name, port, target, edge side / outpost index / None (fade out)
PORT_ROADS = (
    ("west", "s", (21, 62), 0),
    ("west", "n", (21, -3), "n"),
    ("north", "w", (58, 22), None),
    ("north", "e", (88, 20), None),
    ("southeast", "n", (104, 69), None),
    ("southeast", "s", (104, 130), "s"),
)

OUTPOST_MINES = ((29, 64), (13, 80), (98, 32), (114, 47))
WILD_MINES = 8
ORE_CELLS = (30, 44)            # per mine
CLIFF_RUNS = 18
TREE_TARGET = 300               # new trees; the engine heap holds 500 terrain objects
MAX_TERRAIN = 420
SPAWN_CLEARANCE = 17            # cells between a spawn and an outpost rectangle
