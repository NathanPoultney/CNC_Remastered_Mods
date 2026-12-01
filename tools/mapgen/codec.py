"""Codecs for RA scenario files: LCW, base64 packs, INI database, message digest."""
import base64
import hashlib
import struct

CHUNK = 8192
W = 128
CELLS = W * W
NO_TEMPLATE = 0xFFFF
NO_OVERLAY = 0xFF
STAGING_BUFFER = 32000      # GLOBALS.CPP _staging_buffer: hard limit on a decoded pack


# --- LCW -------------------------------------------------------------------------------------

def lcw_decompress(src):
    """Returns (data, bytes consumed)."""
    out, i = bytearray(), 0
    while True:
        op = src[i]
        i += 1
        if not op & 0x80:
            n, dist = (op >> 4) + 3, src[i] | ((op & 15) << 8)
            i += 1
            pos = len(out) - dist
            if pos < 0 or dist == 0:
                raise ValueError("LCW: bad back reference")
        elif not op & 0x40:
            if op == 0x80:
                return bytes(out), i
            n = op & 0x3F
            out += src[i:i + n]
            i += n
            continue
        elif op == 0xFE:
            out += bytes([src[i + 2]]) * (src[i] | src[i + 1] << 8)
            i += 3
            continue
        elif op == 0xFF:
            n, pos = struct.unpack_from("<HH", src, i)
            i += 4
        else:
            n, pos = (op & 0x3F) + 3, src[i] | src[i + 1] << 8
            i += 2
        if pos >= len(out):
            raise ValueError("LCW: reference past end")
        for _ in range(n):
            out.append(out[pos])
            pos += 1


def lcw_compress(src):
    """Greedy matcher with one-step lazy evaluation."""
    n = len(src)
    out, lit = bytearray(), bytearray()
    heads = {}

    def insert(i):
        if i + 3 <= n:
            heads.setdefault(src[i:i + 3], []).append(i)

    def longest(i):
        best = (0, 0, 0)  # saving, length, position
        for p in reversed(heads.get(src[i:i + 3], ())[-400:]):
            limit = n - i
            length = 3
            while length < limit and src[p + length] == src[i + length]:
                length += 1
            if length <= 10 and i - p <= 0xFFF:
                cost = 2
            elif length <= 64:
                cost = 3
            else:
                cost = 5
            if length - cost > best[0]:
                best = (length - cost, length, p)
        return best

    def flush():
        for k in range(0, len(lit), 63):
            part = lit[k:k + 63]
            out.append(0x80 | len(part))
            out.extend(part)
        lit.clear()

    i = 0
    while i < n:
        run = 1
        while i + run < n and src[i + run] == src[i]:
            run += 1
        gain, length, p = longest(i)
        if run >= 65 and run - 4 >= gain:
            flush()
            out.extend((0xFE, run & 255, run >> 8, src[i]))
            for k in (i, i + 1, i + run - 2, i + run - 1):
                insert(k)
            i += run
            continue
        if gain > 0:
            insert(i)
            if i + 1 < n and longest(i + 1)[0] > gain + 1:
                lit.append(src[i])
                i += 1
                continue
            flush()
            if length <= 10 and i - p <= 0xFFF:
                d = i - p
                out.extend((((length - 3) << 4) | (d >> 8), d & 255))
            elif length <= 64:
                out.extend((0xC0 | (length - 3), p & 255, p >> 8))
            else:
                out += b"\xff" + struct.pack("<HH", length, p)
            for k in range(i + 1, i + length):
                insert(k)
            i += length
            continue
        insert(i)
        lit.append(src[i])
        i += 1
    flush()
    out.append(0x80)
    return bytes(out)


def lcw_inplace_ok(comp, raw_len, block=CHUNK):
    """Mimic LCWStraw::Get, which unpacks in place.

    The compressed bytes sit at the end of a buffer of BlockSize + BlockSize/128 + 1 bytes and
    are unpacked to its start, so output must never overtake input that is still unread.
    """
    size = block + block // 128 + 1
    base = size - len(comp)
    if base < 0:
        return False
    i = written = 0
    while True:
        op = comp[i]
        i += 1
        overshoot = 0
        if not op & 0x80:
            n, i = (op >> 4) + 3, i + 1
        elif not op & 0x40:
            if op == 0x80:
                return written == raw_len
            n = op & 0x3F
            if written > base + i:
                return False
            i += n
        elif op == 0xFE:
            n, i = comp[i] | comp[i + 1] << 8, i + 3
            overshoot = 4  # the C run fill writes whole dword pairs
            if n < 8:
                return False
        elif op == 0xFF:
            n, i = struct.unpack_from("<H", comp, i)[0], i + 4
        else:
            n, i = (op & 0x3F) + 3, i + 2
        written += n
        if written + overshoot > base + i and written < raw_len:
            return False
        if written > raw_len:
            return False


def pack(raw):
    """Chunk, compress and frame raw bytes -> (stream, base64 lines)."""
    blob = bytearray()
    for k in range(0, len(raw), CHUNK):
        part = raw[k:k + CHUNK]
        comp = lcw_compress(part)
        if lcw_decompress(comp)[0] != part or not lcw_inplace_ok(comp, len(part)):
            raise ValueError("LCW self check failed")
        blob += struct.pack("<HH", len(comp), len(part)) + comp
    text = base64.b64encode(bytes(blob)).decode()
    return bytes(blob), [text[k:k + 70] for k in range(0, len(text), 70)]


def pack_stream(lines):
    return base64.b64decode("".join(lines))


def chunks(blob):
    i = 0
    while i + 4 <= len(blob):
        comp, raw = struct.unpack_from("<HH", blob, i)
        i += 4
        yield blob[i:i + comp], raw
        i += comp


def unpack(lines):
    out = bytearray()
    for comp, raw in chunks(pack_stream(lines)):
        part, _ = lcw_decompress(comp)
        if len(part) != raw:
            raise ValueError("pack chunk length mismatch")
        out += part
    return bytes(out)


def encode_map(types, icons):
    return struct.pack(f"<{CELLS}H", *types) + bytes(icons)


def decode_map(raw, fmt=3):
    """MapPack bytes -> (types, icons). Format 2 interleaves them."""
    if len(raw) != CELLS * 3:
        raise ValueError(f"MapPack is {len(raw)} bytes")
    if fmt <= 2:
        rows = list(struct.iter_unpack("<HB", raw))
        return [t for t, _ in rows], [i for _, i in rows]
    return list(struct.unpack_from(f"<{CELLS}H", raw)), list(raw[CELLS * 2:])


# --- INI -------------------------------------------------------------------------------------

class Ini:
    """Ordered INI database following INI.CPP's parsing rules."""
    MAX_LINE = 127

    def __init__(self, text=""):
        self.sections = []  # [name, [(key, value), ...]]
        cur = None
        for line in text.replace("\r", "").split("\n"):
            line = line[:self.MAX_LINE].rstrip()
            if line.startswith("[") and "]" in line:
                cur = [line[1:line.index("]")].strip(), []]
                self.sections.append(cur)
                continue
            line = line.split(";")[0]
            if cur is None or "=" not in line:
                continue
            k, v = (s.strip() for s in line.split("=", 1))
            if k and v:
                cur[1].append((k, v))

    def get(self, name):
        for n, items in self.sections:
            if n.lower() == name.lower():
                return items
        return None

    def value(self, name, key, default=None):
        for k, v in self.get(name) or ():
            if k.lower() == key.lower():
                return v
        return default

    def add(self, name, items):
        if self.get(name) is not None:
            raise ValueError(f"duplicate section {name}")
        self.sections.append([name, [(str(k), str(v)) for k, v in items]])

    def text(self):
        out = []
        for name, items in self.sections:
            if items:
                out.append(f"[{name}]\r\n")
                out += [f"{k}={v}\r\n" for k, v in items]
                out.append("\r\n")
        return "".join(out)

    def digest(self):
        """CCINIClass::Calculate_Message_Digest: SHA-1 of the re-serialised database sans [Digest]."""
        clone = Ini()
        clone.sections = [s for s in self.sections if s[0].lower() != "digest"]
        return hashlib.sha1(clone.text().encode("latin1")).digest()

    def digest_b64(self):
        return base64.b64encode(self.digest()).decode()
