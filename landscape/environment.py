"""Build the C2b.2 field guide without regenerating or modifying terrain."""
import base64
import hashlib
import json
import sqlite3
from contextlib import closing
import subprocess
import sys
import zlib
from region import ROOT, SITE, W, N

IDS = json.loads((ROOT/'survey_ids.json').read_text())
STRIDE = 12
VERSION = 'C2b.2/1'


def surface(seed):
    key = IDS[seed]
    with closing(sqlite3.connect((ROOT/'regions.sqlite').as_uri()+'?mode=ro',uri=True)) as db:
        profile, blob = db.execute('SELECT profile,surface FROM regions WHERE id=? AND seed=?',
                                   (key,seed)).fetchone()
    raw = zlib.decompress(blob)
    if len(raw)!=N*SITE.size or hashlib.sha256(f'C2b.1/{seed}/{profile}'.encode()+raw).hexdigest()!=key:
        raise ValueError('source landscape mismatch')
    return raw


def simulate(binary,seed,raw):
    data = subprocess.check_output([binary,str(seed)],input=raw)
    if len(data)!=N*STRIDE or max(data)>100:
        raise ValueError('invalid habitat')
    return data


def means(data, water, centre=None, radius=1):
    if centre is None:
        count = water.count(0)
        return [round(sum(data[k::STRIDE])/count,1) for k in range(STRIDE)]
    x,y = (round(v*8) for v in centre)
    totals = [0]*STRIDE
    count = 0
    for row in range(max(0,y-radius*8),min(W,y+radius*8+1)):
        for col in range(max(0,x-radius*8),min(W,x+radius*8+1)):
            i = row*W+col
            if water[i] or (row-y)**2+(col-x)**2>(radius*8)**2:
                continue
            count += 1
            for k in range(STRIDE):
                totals[k] += data[STRIDE*i+k]
    return [round(v/count,1) for v in totals] if count else []


def main(binary):
    maps = []
    with sqlite3.connect(ROOT/'habitats.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS habitats(id TEXT PRIMARY KEY,terrain TEXT,version TEXT,data BLOB)')
        for seed,parent in enumerate(IDS):
            raw = surface(seed)
            water = raw[16::SITE.size]
            data = simulate(binary,seed,raw)
            key = hashlib.sha256((VERSION+parent).encode()+data).hexdigest()
            db.execute('INSERT OR IGNORE INTO habitats VALUES(?,?,?,?)',
                       (key,parent,VERSION,zlib.compress(data,1)))
            saved, = db.execute('SELECT data FROM habitats WHERE id=?',(key,)).fetchone()
            if zlib.decompress(saved)!=data:
                raise ValueError('habitat replay mismatch')
            avg = means(data,water)
            print(seed,avg)
            if seed==7:
                for point in [(25,24),(26.25,23.75),(37.375,29)]:
                    print(point,means(data,water,point))
            maps.append(dict(id=key,parent=parent,avg=avg,
                             data=base64.b64encode(water+data).decode()))
    html = (ROOT/'environment_template.html').read_text()
    (ROOT/'environment.html').write_text(html.replace('__HABITATS__',json.dumps(maps)))


if __name__=='__main__':
    main(sys.argv[1])
