"""Checks a finished .mpr (read back from disk) against everything the engine and mod rely on."""
import json
import struct
from pathlib import Path

import codec
import corpus
import layout
from generate import (N4, OVERLAY_CRATES, OVERLAY_ORE, OVERLAY_WALLS, cell, dist, grow, occupied,
                      rect_cells, rect_dist, TREES, CLUMPS)
from tiles import BRIDGES, BUILDABLE, DRIVABLE, WATER

# the DLL supplies ant stats before reading the map; a map section would override them
STAT_SECTIONS = ("ANT1", "ANT2", "ANT3", "Mandible", "Super", "TeslaZap")
MAX_FILE = 131072               # Globals.cs MaxMapSize
TERRAIN_HEAP = 500
GROUPS = {"starts": range(0, 2), "spawns": range(26, 42), "objectives": range(42, 58),
          "breaches": range(58, 66)}


class Report:
    def __init__(self):
        self.lines, self.failed = [], 0

    def check(self, ok, text):
        self.failed += not ok
        self.lines.append(("PASS  " if ok else "FAIL  ") + text)

    def info(self, text):
        self.lines.append("      " + text)


def flood(origin, passable):
    seen, todo = ({origin}, [origin]) if origin in passable else (set(), [])
    while todo:
        c = todo.pop()
        for d in N4:
            if c + d in passable and c + d not in seen:
                seen.add(c + d)
                todo.append(c + d)
    return seen


def check_file(r, data, ini):
    r.check(len(data) < MAX_FILE, f"file size {len(data)} < {MAX_FILE}")
    lines = data.decode("latin1").split("\r\n")
    longest = max(map(len, lines))
    r.check(longest <= codec.Ini.MAX_LINE, f"longest line {longest} <= {codec.Ini.MAX_LINE}")
    r.check(b";" not in data, "no ';' (the engine would cut the line there)")
    names = [n.lower() for n, _ in ini.sections]
    r.check(len(names) == len(set(names)), "no duplicate sections")
    dup = [n for n, items in ini.sections if len({k.lower() for k, _ in items}) != len(items)]
    r.check(not dup, f"no duplicate keys {dup or ''}")
    r.check(ini.text().encode("latin1") == data, "file is exactly what the engine would re-serialise")
    r.check("digest" not in names, "no [Digest]: the stock editor would save a stale one, which the engine rejects")
    r.check(ini.value("Basic", "SoloMission") is None, "no SoloMission=0, which the stock editor cannot read")


def check_sections(r, ini):
    r.check(ini.value("Basic", "NewINIFormat") == "3", "[Basic] NewINIFormat=3")
    r.check(ini.value("Antpocalypse", "Version") == "1", "[Antpocalypse] Version=1")
    got = {k.lower(): v for k, v in ini.get("Map") or ()}
    r.check(got == {"theater": "TEMPERATE", "x": "1", "y": "1", "width": "126", "height": "126"},
            f"[Map] TEMPERATE 1,1 126x126")
    for s in STAT_SECTIONS:
        r.check(ini.get(s) is None, f"[{s}] is not overridden")


def check_packs(r, ini):
    for name, size in (("MapPack", codec.CELLS * 3), ("OverlayPack", codec.CELLS)):
        lines = [v for _, v in ini.get(name)]
        blob = codec.pack_stream(lines)
        r.check(len(blob) < codec.STAGING_BUFFER,
                f"{name}: {len(blob)} packed bytes < {codec.STAGING_BUFFER} staging buffer")
        raw = codec.unpack(lines)
        r.check(len(raw) == size, f"{name}: unpacks to {size} bytes")
        r.check(codec.pack(raw)[1] == lines, f"{name}: round-trips byte for byte")
        r.check(all(codec.lcw_inplace_ok(c, n) for c, n in codec.chunks(blob)),
                f"{name}: safe for the engine's in-place decompressor")
        r.check([k for k, _ in ini.get(name)] == [str(i + 1) for i in range(len(lines))],
                f"{name}: keys are 1..{len(lines)}")


def check_cells(r, m, raw_types, raw_icons, tiles, model):
    bad = [c for c in range(codec.CELLS) if raw_types[c] != codec.NO_TEMPLATE
           and not tiles.valid(raw_types[c], raw_icons[c])]
    r.check(not bad, f"every tile exists in the temperate tileset ({len(bad)} bad)")
    e = model.errors(m.types, m.icons, (m.x, m.y, m.w, m.h))
    r.check(not e, f"illegal seams: {len(e)} "
            + " ".join(f"({a % 128},{a // 128})" for _, a, _ in e[:8]))
    used = [o for o in m.overlay if o != codec.NO_OVERLAY]
    r.check(all(o <= 24 and o not in OVERLAY_CRATES for o in used), "overlay ids valid, no crates")
    r.check(all(o == codec.NO_OVERLAY for o in m.overlay[:128] + m.overlay[-128:]),
            "no overlay on the first or last row")
    dirty = [c for c, o in enumerate(m.overlay) if o in OVERLAY_ORE
             and tiles.land(m.types[c], m.icons[c]) not in DRIVABLE]
    r.check(not dirty, f"all ore lies on drivable ground ({len(dirty)} not)")
    r.check(len(m.terrain) <= layout.MAX_TERRAIN < TERRAIN_HEAP,
            f"{len(m.terrain)} terrain objects (engine heap {TERRAIN_HEAP})")
    known = set(TREES) | set(CLUMPS) | {"MINE"}
    r.check(set(m.terrain.values()) <= known, "terrain names are temperate types")
    off = [c for c, n in m.terrain.items() if c % 128 > 124 or any(
        not m.inside(k) for k in occupied(n, c))]
    r.check(not off, f"terrain inside the map ({len(off)} outside)")
    where = [k for c, n in m.terrain.items() for k in occupied(n, c)]
    r.check(len(where) == len(set(where)), "no two terrain objects share a cell")


def check_waypoints(r, m, tiles):
    want = {k for g in GROUPS.values() for k in g}
    r.check(set(m.waypoints) == want, f"waypoints are exactly 0-1, 26-41, 42-57, 58-65")
    r.check(len(set(m.waypoints.values())) == len(m.waypoints), "waypoints are all distinct")
    trees = {k for c, n in m.terrain.items() for k in occupied(n, c)}
    ground = {c for c in range(codec.CELLS) if m.inside(c)
              and tiles.land(m.types[c], m.icons[c]) in DRIVABLE
              and m.overlay[c] not in OVERLAY_WALLS and c not in trees}
    for label, passable in (("", ground),
                            (" with every bridge destroyed",
                             {c for c in ground if m.types[c] not in BRIDGES})):
        reach = [flood(m.waypoints[k], passable) for k in GROUPS["starts"]]
        for name, group in GROUPS.items():
            cut = [k for k in group if not all(m.waypoints[k] in s for s in reach)]
            r.check(not cut, f"{name} reach both bases{label} {cut or ''}")
    tight = [k for k in GROUPS["spawns"] if not grow({m.waypoints[k]}, 1) <= ground]
    r.check(not tight, f"spawns have a clear 3x3 {tight or ''}")
    close = [k for k in GROUPS["spawns"] if min(
        rect_dist(m.waypoints[k], o) for o in layout.OUTPOSTS) < 15]
    r.check(not close, f"spawns are 15+ cells from both outposts {close or ''}")
    close = [k for k in GROUPS["objectives"] if min(
        dist(m.waypoints[k], m.waypoints[s]) for s in (0, 1)) < 21]
    r.check(not close, f"objectives are 21+ cells from both starts {close or ''}")
    for s in (0, 1):
        n = sum(dist(m.waypoints[k], m.waypoints[s]) <= 25 for k in GROUPS["breaches"])
        r.check(n >= 4, f"start {s}: {n} breach sites within 25 cells")
    return ground, trees


def check_bases(r, m, tiles, trees):
    build = {c for c in range(codec.CELLS) if m.inside(c)
             and tiles.land(m.types[c], m.icons[c]) in BUILDABLE
             and m.overlay[c] == codec.NO_OVERLAY and c not in trees
             and m.types[c] not in BRIDGES}
    water = {c for c in range(codec.CELLS) if m.inside(c)
             and tiles.land(m.types[c], m.icons[c]) == WATER}
    yards = {c for c in water if rect_cells(c % 128, c // 128, 3, 3) <= water}
    for s, rect in enumerate(layout.OUTPOSTS):
        x, y = m.waypoints[s] % 128, m.waypoints[s] // 128
        cells = rect_cells(*rect)
        share = len(cells & build) / len(cells)
        r.check(m.waypoints[s] in cells and share >= 0.75,
                f"outpost {s}: {share:.0%} of {rect[2]}x{rect[3]} is buildable")
        r.check(rect_cells(x - 6, y - 6, 13, 13) <= build,
                f"outpost {s}: 13x13 around the start is free")
        near = [c for c in yards if rect_dist(c, rect) <= 14]
        lake = flood(near[0], water) if near else set()
        r.check(len(near) >= 6 and len(lake) >= 100,
                f"outpost {s}: {len(near)} naval yard spots within 14 cells, "
                f"lake of {len(lake)} cells")
        ore = sum(m.overlay[c] in OVERLAY_ORE for c in grow(cells, 2))
        r.check(ore >= 30, f"outpost {s}: {ore} ore cells in or beside it")
    mines = [c for c, n in m.terrain.items() if n == "MINE"]
    rich = [c for c in mines if sum(m.overlay[k] in OVERLAY_ORE for k in grow({c}, 3)) >= 12]
    r.check(len(mines) >= 8 and len(rich) == len(mines),
            f"{len(mines)} ore mines (8 wanted), {len(rich)} with ore around them")
    wild = [c for c in mines if min(rect_dist(c, o) for o in layout.OUTPOSTS) > 8]
    r.check(len(wild) >= 3, f"{len(wild)} of them in no-man's-land")


def check_sidecars(r, path, m):
    tga = path.with_suffix(".tga").read_bytes()
    kind, w, h, bpp, desc = tga[2], *struct.unpack_from("<HHBB", tga, 12)
    r.check((kind, w, h, bpp, desc & 0x20) == (2, 512, 512, 32, 0x20)
            and len(tga) == 18 + 512 * 512 * 4 + 495 + 26, ".tga preview is 512x512, 32-bit, top-left")
    side = json.loads(path.with_suffix(".json").read_text())
    r.check(side == {"MapTileX": 1, "MapTileY": 1, "MapTileWidth": 126, "MapTileHeight": 126,
                     "Theater": "TEMPERATE", "Waypoints": [m.waypoints[0], m.waypoints[1]]},
            ".json sidecar matches the map")


def validate(path, tiles, model):
    path = Path(path)
    r = Report()
    data = path.read_bytes()
    ini = codec.Ini(data.decode("latin1"))
    check_file(r, data, ini)
    check_sections(r, ini)
    check_packs(r, ini)
    raw_types, raw_icons = codec.decode_map(codec.unpack([v for _, v in ini.get("MapPack")]))
    m = corpus.parse(path.stem, data)
    for c in range(codec.CELLS):        # keep bad tiles out of the later checks; reported anyway
        if raw_types[c] != codec.NO_TEMPLATE and not tiles.valid(raw_types[c], raw_icons[c]):
            m.types[c], m.icons[c] = codec.NO_TEMPLATE, 0
    check_cells(r, m, raw_types, raw_icons, tiles, model)
    _, trees = check_waypoints(r, m, tiles)
    check_bases(r, m, tiles, trees)
    check_sidecars(r, path, m)
    return r, m
