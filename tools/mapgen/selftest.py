"""python tools/mapgen/selftest.py: break the built map on purpose; the validator must notice."""
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import codec  # noqa: E402
import corpus  # noqa: E402
import validate  # noqa: E402
from build import CORE_MAP, PROJECT  # noqa: E402
from mix import Install  # noqa: E402
from seams import SeamModel  # noqa: E402
from tiles import IDS, TileSet  # noqa: E402


def edit(ini, name, fn):
    for s in ini.sections:
        if s[0] == name:
            s[1] = fn(list(s[1]))


def set_key(name, key, value):
    return lambda ini: edit(ini, name, lambda it: [(k, value if k == key else v) for k, v in it])


def tiles_edit(fn):
    def run(ini):
        types, icons = codec.decode_map(codec.unpack([v for _, v in ini.get("MapPack")]))
        fn(types, icons)
        lines = codec.pack(codec.encode_map(types, icons))[1]
        edit(ini, "MapPack", lambda _: [(str(i), v) for i, v in enumerate(lines, 1)])
    return run


def lone_cliff(types, icons):
    types[110 * 128 + 110], icons[110 * 128 + 110] = IDS["s02"], 0


def lone_water_near_grass(types, icons):
    types[120 * 128 + 30], icons[120 * 128 + 30] = IDS["w1"], 0


def wall_off(types, icons):
    for y in range(128):
        types[y * 128 + 40], icons[y * 128 + 40] = IDS["w1"], 0


def bad_tile(types, icons):
    types[5000], icons[5000] = IDS["sh01"], 0


CASES = [
    ("cliff fragment on grass", tiles_edit(lone_cliff), "illegal seams"),
    ("water touching grass", tiles_edit(lone_water_near_grass), "illegal seams"),
    ("map cut in two", tiles_edit(wall_off), "reach both bases"),
    ("tile that does not exist", tiles_edit(bad_tile), "every tile exists"),
    ("spawn in a lake", set_key("Waypoints", "26", str(99 * 128 + 17)), "spawns reach both bases"),
    ("extra waypoint 5", lambda i: edit(i, "Waypoints", lambda it: it + [("5", "4000")]),
     "waypoints are exactly"),
    ("[Super] override", lambda i: i.sections.insert(1, ["Super", [("InfDeath", "2")]]),
     "[Super] is not overridden"),
    ("[ANT1] override", lambda i: i.sections.insert(1, ["ANT1", [("Strength", "1")]]),
     "[ANT1] is not overridden"),
    ("missing marker", lambda i: i.sections.remove(
        next(s for s in i.sections if s[0] == "Antpocalypse")), "[Antpocalypse]"),
    ("tree on a tree", lambda i: edit(i, "TERRAIN", lambda it: it + [("1300", "TC03"),
                                                                     ("1301", "TC03")]),
     "no two terrain objects"),
]


def main():
    install = Install()
    tiles = TileSet(install)
    maps = corpus.load(install, tiles)
    model = SeamModel(tiles, maps, trusted=(CORE_MAP,))
    src = PROJECT / "build" / "map" / "Antpocalypse.mpr"
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / src.name
        for ext in (".tga", ".json"):
            shutil.copy(src.with_suffix(ext), path.with_suffix(ext))

        def run(label, data, expect):
            nonlocal bad
            path.write_bytes(data)
            report, _ = validate.validate(path, tiles, model)
            fails = [l for l in report.lines if l.startswith("FAIL")]
            ok = any(expect in l for l in fails) if expect else not fails
            bad += not ok
            print("ok  " if ok else "BAD ", label, "->", (fails or ["no failure"])[0][:90])

        original = src.read_bytes()
        run("untouched", original, None)
        run("one byte changed", original.replace(b"Name=Antpocalypse", b"Name=Antpocalypsf"), "[Digest]")
        for label, fn, expect in CASES:
            ini = codec.Ini(original.decode("latin1"))
            fn(ini)
            ini.sections = [s for s in ini.sections if s[0] != "Digest"]
            ini.add("Digest", [("1", ini.digest_b64())])
            run(label, ini.text().encode("latin1"), expect)
        # the learned rules themselves: shipped maps left out of the corpus must look legal
        for name in ("SCMM9EA", "SCG05EA", "SCA02EA"):
            held = next(m for m in maps if m.name == name)
            other = SeamModel(tiles, [m for m in maps if m is not held], min_maps=1)
            n = len(other.errors(held.types, held.icons, (held.x, held.y, held.w, held.h)))
            total = sum(1 for _ in SeamModel._pairs(held))
            bad += n > total * 0.04
            print("ok  " if n <= total * 0.04 else "BAD ",
                  f"held-out {name}: {n} of {total} seams unknown")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
