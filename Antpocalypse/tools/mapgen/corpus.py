"""The shipped temperate maps, decoded straight from the install's archives."""
import itertools
import string

import codec


class ShippedMap:
    def __init__(self, name, ini, types, icons):
        self.name, self.ini, self.types, self.icons = name, ini, types, icons
        self.x, self.y, self.w, self.h = (int(ini.value("Map", k)) for k in
                                          ("X", "Y", "Width", "Height"))
        lines = ini.get("OverlayPack")
        self.overlay = (list(codec.unpack([v for _, v in lines])) if lines
                        else [codec.NO_OVERLAY] * codec.CELLS)
        self.terrain = {int(k): v.split(",")[0].upper() for k, v in ini.get("TERRAIN") or ()}
        self.waypoints = {int(k): int(v) for k, v in ini.get("Waypoints") or ()}

    def inside(self, cell):
        x, y = cell % codec.W, cell // codec.W
        return self.x <= x < self.x + self.w and self.y <= y < self.y + self.h


def parse(name, data, tiles=None):
    """Decode one scenario; clear-ground spellings (0, 255, invalid tiles) become NO_TEMPLATE."""
    ini = codec.Ini(data.decode("latin1"))
    pack = ini.get("MapPack")
    if pack is None:
        return None
    types, icons = codec.decode_map(codec.unpack([v for _, v in pack]),
                                    int(ini.value("Basic", "NewINIFormat", "0")))
    for c in range(codec.CELLS):
        if types[c] in (0, 255, codec.NO_TEMPLATE) or (
                tiles and not tiles.valid(types[c], icons[c])):
            types[c], icons[c] = codec.NO_TEMPLATE, 0
    return ShippedMap(name, ini, types, icons)


def scenario_names():
    alnum = string.digits + string.ascii_uppercase
    for side, a, b, var in itertools.product("AGUM", alnum, alnum, "ABC"):
        yield f"SC{side}{a}{b}E{var}.INI"


def load(install, tiles):
    maps = []
    for name in scenario_names():
        hit = install.find(name)
        if not hit:
            continue
        ini = codec.Ini(hit[1].decode("latin1"))
        if (ini.value("Map", "Theater") or "").upper() != "TEMPERATE":
            continue
        m = parse(name[:-4], hit[1], tiles)
        if m:
            maps.append(m)
    return maps
