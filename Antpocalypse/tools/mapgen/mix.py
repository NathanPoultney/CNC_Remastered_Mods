"""Read-only access to Red Alert MIX archives, including RSA/Blowfish-encrypted headers.

Everything is read from the user's own install into memory. Nothing is extracted to disk.
"""
import base64
import struct
from pathlib import Path

DEFAULT_INSTALL = Path(r"D:\SteamLibrary\steamapps\common\CnCRemastered")
FLAG_DIGEST = 0x00010000
FLAG_ENCRYPTED = 0x00020000

# CONST.CPP [PublicKey]: ASN.1 INTEGER modulus, exponent 65537.
_PUBKEY = base64.b64decode("AihRvNoIbTn85FZRYNZRcT+i6KpU+maCsEqr3Q5q+LDB5tH7Tz2qQ38V")
_N = int.from_bytes(_PUBKEY[2:], "big")
_E = 0x10001
_M32 = 0xFFFFFFFF


def _pi_words(count):
    """The first `count` 32-bit words of the fractional part of pi (Blowfish's constants)."""
    bits = count * 32 + 64
    one = 1 << bits

    def arctan_inv(x):
        total = term = one // x
        n, sign = 3, -1
        while term:
            term //= x * x
            total += sign * (term // n)
            n, sign = n + 2, -sign
        return total

    pi = 4 * (4 * arctan_inv(5) - arctan_inv(239))
    frac = pi & (one - 1)
    return [(frac >> (bits - 32 * (i + 1))) & _M32 for i in range(count)]


class Blowfish:
    _init = None

    def __init__(self, key):
        if Blowfish._init is None:
            Blowfish._init = _pi_words(18 + 1024)
        words = Blowfish._init
        self.p = list(words[:18])
        self.s = [list(words[18 + 256 * i:18 + 256 * (i + 1)]) for i in range(4)]
        for i in range(18):
            self.p[i] ^= int.from_bytes(bytes(key[(i * 4 + j) % len(key)] for j in range(4)), "big")
        l = r = 0
        for i in range(0, 18, 2):
            l, r = self._crypt(l, r, self.p)
            self.p[i], self.p[i + 1] = l, r
        for box in self.s:
            for i in range(0, 256, 2):
                l, r = self._crypt(l, r, self.p)
                box[i], box[i + 1] = l, r

    def _crypt(self, l, r, p):
        s0, s1, s2, s3 = self.s
        for i in range(16):
            l ^= p[i]
            r ^= ((((s0[l >> 24] + s1[(l >> 16) & 255]) ^ s2[(l >> 8) & 255]) + s3[l & 255]) & _M32)
            l, r = r, l
        l, r = r, l
        return l ^ p[17], r ^ p[16]

    def decrypt(self, data):
        rev = self.p[::-1]
        out = bytearray()
        for i in range(0, len(data) - 7, 8):
            l, r = struct.unpack_from(">II", data, i)
            out += struct.pack(">II", *self._crypt(l, r, rev))
        return bytes(out)


def _decrypt_key(block80):
    out = b""
    for i in (0, 40):
        v = pow(int.from_bytes(block80[i:i + 40], "little"), _E, _N)
        out += v.to_bytes(40, "little")[:39]
    return out[:56]


def name_id(name):
    """RA's rolling filename checksum."""
    data = name.upper().encode("ascii")
    data += b"\0" * (-len(data) % 4)
    crc = 0
    for (word,) in struct.iter_unpack("<I", data):
        crc = (((crc << 1) | (crc >> 31)) + word) & _M32
    return crc


class Mix:
    """A MIX file opened from a path, or nested inside another one at (base, size)."""

    def __init__(self, path, base=0, size=None):
        self.path, self.base = Path(path), base
        self.size = size if size is not None else self.path.stat().st_size - base
        with open(self.path, "rb") as f:
            self._read_header(f)

    def _read_header(self, f):
        f.seek(self.base)
        head = f.read(4)
        flags = struct.unpack("<I", head)[0]
        if flags & 0xFFFF:  # plain TD-style header
            f.seek(self.base)
            count, _ = struct.unpack("<HI", f.read(6))
            table, start = f.read(count * 12), 6 + count * 12
        elif flags & FLAG_ENCRYPTED:
            fish = Blowfish(_decrypt_key(f.read(80)))
            first = fish.decrypt(f.read(8))
            count, _ = struct.unpack_from("<HI", first)
            blocks = (6 + count * 12 + 7) // 8
            table = (first + fish.decrypt(f.read((blocks - 1) * 8)))[6:6 + count * 12]
            start = 4 + 80 + blocks * 8
        else:
            count, _ = struct.unpack("<HI", f.read(6))
            table, start = f.read(count * 12), 10 + count * 12
        if len(table) != count * 12:
            raise ValueError(f"{self.path}: truncated MIX index")
        self.data_start = self.base + start
        self.index = {i: (o, s) for i, o, s in struct.iter_unpack("<III", table)}
        if any(start + o + s > self.size for o, s in self.index.values()):
            raise ValueError(f"{self.path}: MIX index points outside the file")

    def __contains__(self, name):
        return name_id(name) in self.index

    def read(self, name):
        offset, size = self.index[name_id(name)]
        with open(self.path, "rb") as f:
            f.seek(self.data_start + offset)
            return f.read(size)

    def open_mix(self, name):
        offset, size = self.index[name_id(name)]
        return Mix(self.path, self.data_start + offset, size)


class Install:
    """Finds a game file in the install's archives (searched lazily, first hit wins)."""

    TOP = ("COUNTERSTRIKE/MAIN.MIX", "AFTERMATH/MAIN.MIX", "CD1/MAIN.MIX",
           "CD1/EXPAND.MIX", "CD1/EXPAND2.MIX", "CD1/REDALERT.MIX")
    NESTED = ("GENERAL.MIX", "CONQUER.MIX", "TEMPERAT.MIX", "LOCAL.MIX")

    def __init__(self, root=DEFAULT_INSTALL):
        self.root = Path(root)
        self.mixes = []
        base = self.root / "Data" / "CNCDATA" / "RED_ALERT"
        for rel in self.TOP:
            if not (base / rel).exists():
                continue
            top = Mix(base / rel)
            self.mixes.append((rel, top))
            for sub in self.NESTED:
                if sub in top:
                    self.mixes.append((f"{rel}/{sub}", top.open_mix(sub)))
        if not self.mixes:
            raise FileNotFoundError(f"no Red Alert MIX files under {base}")

    def find(self, name):
        for label, mix in self.mixes:
            if name in mix:
                return label, mix.read(name)
        return None

    def read(self, name):
        hit = self.find(name)
        if hit is None:
            raise KeyError(name)
        return hit[1]
