"""python tools/mapgen/build.py [--fortress]: generate, write and validate an Antpocalypse map."""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import codec  # noqa: E402
import corpus  # noqa: E402
import layout  # noqa: E402
import render  # noqa: E402
import validate  # noqa: E402
from generate import Generator  # noqa: E402
from mix import DEFAULT_INSTALL, Install  # noqa: E402
from seams import SeamModel  # noqa: E402
from tiles import TileSet  # noqa: E402

PROJECT = Path(__file__).resolve().parents[2]
CORE_MAP = "SCA01EA"


def make_ini(g, title, fortress):
    ini = codec.Ini()
    ini.add("Basic", [("Name", title), ("Intro", "<none>"), ("Brief", "<none>"),
                      ("Win", "<none>"), ("Lose", "<none>"), ("Action", "<none>"),
                      ("Player", "Greece"), ("Theme", "No theme"), ("CarryOverMoney", "0"),
                      ("NewINIFormat", "3"), ("Official", "no")])   # the stock editor refuses 0 and 1 as booleans
    ini.add("Antpocalypse", [("Version", "1")] + ([("Layout", "Fortress")] if fortress else []))
    ini.add("Map", [("Theater", "TEMPERATE"), ("X", 1), ("Y", 1), ("Width", 126), ("Height", 126)])
    ini.add("Waypoints", sorted(g.waypoints.items()))
    _, lines = codec.pack(codec.encode_map(g.world.types, g.world.icons))
    ini.add("MapPack", list(enumerate(lines, 1)))
    ini.add("TERRAIN", sorted(g.terrain.items()))
    ini.add("Base", [("Player", "Greece"), ("Count", 0)])
    _, lines = codec.pack(bytes(g.overlay))
    ini.add("OverlayPack", list(enumerate(lines, 1)))
    # No [Digest]: the stock editor keeps an old one when it saves, and the game rejects a wrong one but accepts none.
    return ini


def write(g, renderer, out, name, title, fortress):
    out.mkdir(parents=True, exist_ok=True)
    path = out / f"{name}.mpr"
    path.write_bytes(make_ini(g, title, fortress).text().encode("latin1"))
    img = renderer.image(g.world.types, g.world.icons, g.overlay)
    render.save_tga(path.with_suffix(".tga"), render.crop(img, 1, 1, 126, 126))
    path.with_suffix(".json").write_text(json.dumps(
        {"MapTileX": 1, "MapTileY": 1, "MapTileWidth": 126, "MapTileHeight": 126,
         "Theater": "TEMPERATE", "Waypoints": [g.waypoints[0], g.waypoints[1]]},
        separators=(",", ":")))
    return path


def write_render(path, m, renderer):
    """Full-map picture of what was read back from disk, waypoints marked."""
    img = renderer.image(m.types, m.icons, m.overlay, m.terrain)
    marks = [(k, c, "lime" if k < 2 else "red" if k < 42 else "cyan" if k < 58 else "orange")
             for k, c in m.waypoints.items()]
    render.save_png(path, render.crop(img, 1, 1, 126, 126), 0.5, marks, (1, 1))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--install", type=Path, default=DEFAULT_INSTALL, help="game folder (read-only)")
    ap.add_argument("--out", type=Path, default=PROJECT / "build" / "map")
    ap.add_argument("--fortress", action="store_true", help="the second map: one gate in a cliff line")
    ap.add_argument("--name")
    ap.add_argument("--seed", type=int, default=layout.DEFAULT_SEED)
    ap.add_argument("--validate-only", action="store_true", help="check the existing file")
    ap.add_argument("--quiet", action="store_true", help="only print failures and the verdict")
    args = ap.parse_args()
    title = "Antpocalypse Fortress" if args.fortress else "Antpocalypse"
    args.name = args.name or title.replace(" ", "")
    if args.fortress:
        import generate
        import layout_fortress
        generate.layout = validate.layout = layout_fortress
    log = (lambda *_: None) if args.quiet else print

    install = Install(args.install)
    tiles = TileSet(install)
    maps = corpus.load(install, tiles)
    core = next(m for m in maps if m.name == CORE_MAP)
    model = SeamModel(tiles, maps, trusted=(CORE_MAP,))
    renderer = render.Renderer(install, tiles)
    log(f"{len(tiles.templates)} templates, {len(maps)} shipped temperate maps, "
        f"{len(model.support)} tile seams learned")

    path = args.out / f"{args.name}.mpr"
    notes = None
    if not args.validate_only:
        from generate_fortress import FortressGenerator
        g = (FortressGenerator if args.fortress else Generator)(tiles, model, core, args.seed, log).build()
        path = write(g, renderer, args.out, args.name, title, args.fortress)
        notes = g.notes
    report, m = validate.validate(path, tiles, model, args.fortress)
    write_render(path.with_suffix(".png"), m, renderer)
    lines = [f"seed {args.seed}" if notes is not None else "validate only"]
    lines += report.lines
    if notes is not None:
        lines += ["", f"fallbacks used: {len(notes)}"] + ["  " + n for n in notes]
    verdict = "VALIDATION PASSED" if not report.failed else f"VALIDATION FAILED ({report.failed})"
    (args.out / f"{args.name}.report.txt").write_text("\n".join(lines + ["", verdict]) + "\n")
    for line in report.lines:
        if not args.quiet or line.startswith("FAIL"):
            print(line)
    print(verdict, path)
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
