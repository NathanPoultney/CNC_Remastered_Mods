"""Extract files from a Petroglyph MEG/PGM archive: meg_extract.py archive outdir [substring]"""
import struct, sys, pathlib
def entries(path):
    d = pathlib.Path(path).read_bytes()
    magic, ver, hdr, nfiles, nstr, strsz = struct.unpack_from('<IIIIII', d, 0)
    if magic not in (0xFFFFFFFF, 0x8FFFFFFF): raise SystemExit('unexpected MEG magic %x' % magic)
    p = 24; names = []
    for _ in range(nstr):
        n, = struct.unpack_from('<H', d, p); p += 2
        names.append(d[p:p+n].decode('ascii')); p += n
    for i in range(nfiles):
        fl, crc, idx, size, off, ni = struct.unpack_from('<HIiIIH', d, p); p += 20
        yield names[ni], d[off:off+size]
if __name__ == '__main__':
    out = pathlib.Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
    sub = sys.argv[3].upper() if len(sys.argv) > 3 else ''
    for n, b in entries(sys.argv[1]):
        if sub in n.upper():
            leaf = n.replace(chr(92), '/').split('/')[-1]   # leaf only: never trust archive paths
            (out / leaf).write_bytes(b); print(leaf, len(b))
