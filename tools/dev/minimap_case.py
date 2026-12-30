#!/usr/bin/env python3
"""Write a map's own minimap data for "minimap_check.exe fix detect FILE".

usage: minimap_case.py FOLDER OUT x0,y0,x1,y1 TOLERANCE
FOLDER holds the map's regions.esf, its *lookup.tga and its regions table(s) (any other files); x0..y1 is the area
the minimap should end up with.
"""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from esf import Esf

folder, out, want, tol = sys.argv[1], sys.argv[2], [float(x) for x in sys.argv[3].split(',')], float(sys.argv[4])
files = [os.path.join(folder, f) for f in sorted(os.listdir(folder))]
root = Esf(open([f for f in files if f.endswith('regions.esf')][0], 'rb').read()).root
th = root.first('theatres')
while th.name != 'theatre': th = th.kids[0]
tga = open([f for f in files if f.endswith('lookup.tga')][0], 'rb').read()
table = b''.join(open(f, 'rb').read() for f in files if not f.endswith(('.esf', '.tga')))
n = struct.unpack_from('<H', tga, 5)[0]; w, h = struct.unpack_from('<HH', tga, 12)
assert tga[1] == 1 and tga[2] == 1 and tga[7] == 24, 'not an uncompressed 256-colour TGA with a 24-bit palette'
pal = b''.join(bytes((tga[18 + 3 * i + 2], tga[18 + 3 * i + 1], tga[18 + 3 * i], 255)) for i in range(n))
regs = []
for k in root.first('region_data').first('regions').kids:
    name, kind, lo, hi = (v.val for v in k.kids[:4])
    rgb = (1, 2, 3); key = struct.pack('<H', len(name)) + name.encode('utf-16le'); i = table.find(key)
    if i >= 0:
        i += len(key); i += 2 + 2 * struct.unpack_from('<H', table, i)[0]; rgb = struct.unpack_from('<3I', table, i)
    regs.append(struct.pack('<i4f4B', 0 if kind == 'land' else 1, *lo, *hi, *rgb, 0))
with open(out, 'wb') as f:
    f.write(struct.pack('<4I4f4ff', w, h, n, len(regs), *th.kids[1].val, *th.kids[2].val, *want, tol))
    f.write(pal + tga[18 + 3 * n:18 + 3 * n + w * h] + b''.join(regs))
print(f'{out}: {w} x {h}, {len(regs)} regions')
