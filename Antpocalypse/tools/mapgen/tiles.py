"""Temperate template tiles: ids, sizes, land types and classic art, read from the install."""
import struct

import numpy as np

# TemplateTypes.cs / CDATA.CPP ids of every template that exists in the temperate theater.
_NAMES = """
    0:clear1 1:w1 2:w2 3:sh01 4:sh02 5:sh03 6:sh04 7:sh05 8:sh06 9:sh07 10:sh08 11:sh09 12:sh10
    13:sh11 14:sh12 15:sh13 16:sh14 17:sh15 18:sh16 19:sh17 20:sh18 21:sh19 22:sh20 23:sh21 24:sh22
    25:sh23 26:sh24 27:sh25 28:sh26 29:sh27 30:sh28 31:sh29 32:sh30 33:sh31 34:sh32 35:sh33 36:sh34
    37:sh35 38:sh36 39:sh37 40:sh38 41:sh39 42:sh40 43:sh41 44:sh42 45:sh43 46:sh44 47:sh45 48:sh46
    49:sh47 50:sh48 51:sh49 52:sh50 53:sh51 54:sh52 55:sh53 56:sh54 57:sh55 58:sh56 59:wc01 60:wc02
    61:wc03 62:wc04 63:wc05 64:wc06 65:wc07 66:wc08 67:wc09 68:wc10 69:wc11 70:wc12 71:wc13 72:wc14
    73:wc15 74:wc16 75:wc17 76:wc18 77:wc19 78:wc20 79:wc21 80:wc22 81:wc23 82:wc24 83:wc25 84:wc26
    85:wc27 86:wc28 87:wc29 88:wc30 89:wc31 90:wc32 91:wc33 92:wc34 93:wc35 94:wc36 95:wc37 96:wc38
    97:b1 98:b2 99:b3 100:b4 101:b5 102:b6 103:p01 104:p02 105:p03 106:p04 107:p07 108:p08 109:p13
    110:p14 111:p15 112:rv01 113:rv02 114:rv03 115:rv04 116:rv05 117:rv06 118:rv07 119:rv08 120:rv09
    121:rv10 122:rv11 123:rv12 124:rv13 125:falls1 126:falls1a 127:falls2 128:falls2a 129:ford1
    130:ford2 131:bridge1 132:bridge1d 133:bridge2 134:bridge2d 135:s01 136:s02 137:s03 138:s04
    139:s05 140:s06 141:s07 142:s08 143:s09 144:s10 145:s11 146:s12 147:s13 148:s14 149:s15 150:s16
    151:s17 152:s18 153:s19 154:s20 155:s21 156:s22 157:s23 158:s24 159:s25 160:s26 161:s27 162:s28
    163:s29 164:s30 165:s31 166:s32 167:s33 168:s34 169:s35 170:s36 171:s37 172:s38 173:d01 174:d02
    175:d03 176:d04 177:d05 178:d06 179:d07 180:d08 181:d09 182:d10 183:d11 184:d12 185:d13 186:d14
    187:d15 188:d16 189:d17 190:d18 191:d19 192:d20 193:d21 194:d22 195:d23 196:d24 197:d25 198:d26
    199:d27 200:d28 201:d29 202:d30 203:d31 204:d32 205:d33 206:d34 207:d35 208:d36 209:d37 210:d38
    211:d39 212:d40 213:d41 214:d42 215:d43 216:rf01 217:rf02 218:rf03 219:rf04 220:rf05 221:rf06
    222:rf07 223:rf08 224:rf09 225:rf10 226:rf11 227:d44 228:d45 229:rv14 230:rv15 231:rc01 232:rc02
    233:rc03 234:rc04 235:br1a 236:br1b 237:br1c 238:br2a 239:br2b 240:br2c 241:br3a 242:br3b
    243:br3c 244:br3d 245:br3e 246:br3f 247:f01 248:f02 249:f03 250:f04 251:f05 252:f06 378:bridge1h
    379:bridge2h 380:br1x 381:br2x 382:bridge1x 383:bridge2x 400:hill01
"""
TEMPLATE_NAMES = {int(a): b for a, b in (p.split(":") for p in _NAMES.split())}
IDS = {b: a for a, b in TEMPLATE_NAMES.items()}

CLEAR, BEACH, ROCK, ROAD, WATER, RIVER, ROUGH = range(7)
LAND_NAMES = ("clear", "beach", "rock", "road", "water", "river", "rough")
# CDATA.CPP TemplateTypeClass::Land_Type
_COLOR_LAND = [CLEAR] * 6 + [BEACH, CLEAR, ROCK, ROAD, WATER, RIVER, CLEAR, CLEAR, ROUGH, CLEAR]
# RULES.INI: Track / Foot cost is zero for these
DRIVABLE = {CLEAR, BEACH, ROAD, ROUGH}
BUILDABLE = {CLEAR, ROAD}
# CELL.CPP Is_Bridge_Here: never buildable
BRIDGES = {IDS[n] for n in ("bridge1", "bridge1h", "bridge1d", "bridge2", "bridge2h", "bridge2d",
                            "br1a", "br1b", "br2a", "br2b", "br3a", "br3b", "br3c", "br3d",
                            "br3e", "br3f")}
CLEAR1 = 0
PX = 24


class Template:
    def __init__(self, tid, name, data):
        self.id, self.name = tid, name
        (w, h, count, _, self.w, self.h, _size, icons, _pal, _remap, _trans, cmap, imap
         ) = struct.unpack_from("<6h7i", data)
        if (w, h) != (PX, PX):
            raise ValueError(f"{name}: icon size {w}x{h}")
        n = self.w * self.h
        land = data[cmap:cmap + n]
        index = data[imap:imap + (count if tid == CLEAR1 else n)]
        self.pixels = {}
        for i, a in enumerate(index):
            if a != 0xFF:
                o = icons + a * PX * PX
                self.pixels[i] = np.frombuffer(data, np.uint8, PX * PX, o).reshape(PX, PX)
        self.icons = sorted(self.pixels)
        # the engine indexes the control map with icon % (w*h)
        self.land = {i: _COLOR_LAND[land[i % n] & 15] for i in self.icons}

    def xy(self, icon):
        return icon % self.w, icon // self.w


class TileSet:
    def __init__(self, install):
        self.templates = {}
        for tid, name in TEMPLATE_NAMES.items():
            hit = install.find(name.upper() + ".TEM")
            if hit:
                self.templates[tid] = Template(tid, name, hit[1])
        pal = np.frombuffer(install.read("TEMPERAT.PAL"), np.uint8).reshape(256, 3)
        self.palette = (pal.astype(np.uint16) * 255 // 63).clip(0, 255).astype(np.uint8)

    def valid(self, t, i):
        t = self.templates.get(t)
        return t is not None and i in t.pixels

    def land(self, t, i):
        if t in (CLEAR1, 0xFFFF, 0xFF):
            return CLEAR
        tmpl = self.templates[t]
        return tmpl.land[i]

    def rgb(self, t, i, cell):
        if t in (0xFFFF, 0xFF, CLEAR1):
            t, i = CLEAR1, (cell & 3) | ((cell >> 5) & 12)
        return self.palette[self.templates[t].pixels[i]]
