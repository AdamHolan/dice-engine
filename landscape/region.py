"""C2b.1 regional snapshots and offline field atlas."""
import base64
import hashlib
import json
from pathlib import Path
import sqlite3
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parent
PROFILE = json.loads((ROOT/'treedale.json').read_text())
KEYS = 'sea_tip_km half_width_km axis_km peak_m basin_m west_woods north_woods'.split()
SITE = struct.Struct('=iiIIBBBB')
W = 401
N = W*W


def generate(binary, seed, profile=PROFILE):
    raw = subprocess.check_output([binary, str(seed), *(str(profile[k]) for k in KEYS)])
    if len(raw) != SITE.size*N:
        raise ValueError('unexpected regional surface')
    return raw


def evaluate(raw):
    sea = lake = wet = west = south = centre = peaks = 0
    tip = W
    for i, (z, _, _, _, water, canopy, meadow, slope) in enumerate(SITE.iter_unpack(raw)):
        x, y = i%W, i//W
        if water == 4:
            sea += 1
            tip = min(tip,x)
        lake += water == 3
        wet += water == 5
        if x < 80:
            west += canopy
        if y >= 321:
            south += meadow
        if 160 <= x <= 240 and 160 <= y <= 240:
            centre += not water and slope <= 10
        if x < 80 and y < 80:
            peaks += z/100
    return dict(sea=round(100*sea/N,1), lakes=round(100*lake/N,1),
                wet=round(100*wet/N,1), tip=tip/8, west=round(west/(80*W)),
                south=round(south/(80*W)), flat=round(100*centre/81**2),
                nw=round(peaks/6400))


def pack(raw):
    data = bytearray()
    for z, _, _, _, water, canopy, meadow, _ in SITE.iter_unpack(raw):
        data.extend(struct.pack('<hBBB', round(z/10), water, canopy, meadow))
    return base64.b64encode(data).decode()


def main(binary):
    profile = json.dumps(PROFILE,sort_keys=True)
    maps = []
    with sqlite3.connect(ROOT/'regions.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS regions(id TEXT PRIMARY KEY,seed INTEGER,profile TEXT,surface BLOB)')
        for seed in range(12):
            raw = generate(binary,seed)
            key = hashlib.sha256(f'C2b.1/{seed}/{profile}'.encode()+raw).hexdigest()
            db.execute('INSERT OR IGNORE INTO regions VALUES(?,?,?,?)',(key,seed,profile,zlib.compress(raw,1)))
            saved, = db.execute('SELECT surface FROM regions WHERE id=?',(key,)).fetchone()
            if zlib.decompress(saved) != raw:
                raise ValueError('snapshot mismatch')
            stats = evaluate(raw)
            print(seed,stats)
            maps.append(dict(seed=seed,id=key,stats=stats,data=pack(raw)))
    template = (ROOT/'region_template.html').read_text()
    (ROOT/'region.html').write_text(template.replace('__MAPS__',json.dumps(maps)))


if __name__ == '__main__':
    main(sys.argv[1])
