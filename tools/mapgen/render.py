"""Classic-art rendering of a map (PNG for inspection, TGA for the lobby preview)."""
import struct

import numpy as np
from PIL import Image, ImageDraw

import codec
from tiles import PX

OVERLAY_NAMES = {i: n for i, n in enumerate(
    "sbag cycl brik barb wood gold01 gold02 gold03 gold04 gem01 gem02 gem03 gem04 v12 v13 v14 "
    "v15 v16 v17 v18 fpls wcrate scrate fenc wwcrate".split())}


def shp_frame(data, frame=0):
    """Decode a key frame of an RA SHP (compressed shape) file."""
    count, _, _, w, h = struct.unpack_from("<5H", data)
    off = struct.unpack_from("<I", data, 14 + 8 * min(frame, count - 1))[0]
    if off >> 24 != 0x80:
        off = struct.unpack_from("<I", data, 14)[0]
    raw, _ = codec.lcw_decompress(data[off & 0xFFFFFF:])
    return np.frombuffer(raw[:w * h], np.uint8).reshape(h, w)


class Renderer:
    def __init__(self, install, tiles):
        self.install, self.tiles = install, tiles
        self.cache = {}

    def sprite(self, name, frame=0):
        key = (name.lower(), frame)
        if key not in self.cache:
            hit = self.install.find(name.upper() + ".TEM") or self.install.find(name.upper() + ".SHP")
            try:
                self.cache[key] = shp_frame(hit[1], frame)
            except Exception:
                self.cache[key] = None
        return self.cache[key]

    def blit(self, img, name, cell, frame=0):
        px = self.sprite(name, frame)
        if px is None:
            return
        x, y = cell % codec.W * PX, cell // codec.W * PX
        h, w = min(px.shape[0], img.shape[0] - y), min(px.shape[1], img.shape[1] - x)
        px = px[:h, :w]
        dst = img[y:y + h, x:x + w]
        shadow = px == 4
        solid = (px != 0) & ~shadow
        dst[shadow] //= 2
        dst[solid] = self.tiles.palette[px[solid]]

    def image(self, types, icons, overlay=None, terrain=None):
        img = np.zeros((codec.W * PX, codec.W * PX, 3), np.uint8)
        for c in range(codec.CELLS):
            x, y = c % codec.W * PX, c // codec.W * PX
            img[y:y + PX, x:x + PX] = self.tiles.rgb(types[c], icons[c], c)
        if overlay:
            for c, o in enumerate(overlay):
                if o != codec.NO_OVERLAY:
                    self.blit(img, OVERLAY_NAMES[o], c, 8 if 5 <= o <= 8 else 0)
        for c, name in sorted((terrain or {}).items()):
            self.blit(img, name, c)
        return img


def crop(img, x, y, w, h):
    return img[y * PX:(y + h) * PX, x * PX:(x + w) * PX]


def save_png(path, img, scale=1.0, marks=(), origin=(0, 0)):
    im = Image.fromarray(img)
    if scale != 1.0:
        im = im.resize((int(im.width * scale), int(im.height * scale)), Image.LANCZOS)
    draw = ImageDraw.Draw(im)
    for label, cell, color in marks:
        x = (cell % codec.W - origin[0] + 0.5) * PX * scale
        y = (cell // codec.W - origin[1] + 0.5) * PX * scale
        r = max(5, 8 * scale)
        draw.ellipse((x - r, y - r, x + r, y + r), fill=color, outline="black")
        draw.text((x, y), str(label), fill="black", anchor="mm")
    im.save(path)


def save_tga(path, img, size=512):
    """Uncompressed 32-bit top-left TGA with the editor's extension area and footer, letterboxed like the editor's preview."""
    im = Image.fromarray(img)
    k = min(size / im.width, size / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (size, size), (0, 0, 0, 255))
    out.paste(im, ((size - im.width) // 2, (size - im.height) // 2))
    bgra = np.asarray(out)[:, :, [2, 1, 0, 3]].tobytes()
    header = struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, size, size, 32, 0x28)
    ext = struct.pack("<H", 495) + bytes(492) + b""  # 3 = alpha is meaningful
    footer = struct.pack("<II", len(header) + len(bgra), 0) + b"TRUEVISION-XFILE.\0"
    with open(path, "wb") as f:
        f.write(header + bgra + ext + footer)
