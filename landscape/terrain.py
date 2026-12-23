"""C2. Standalone local terrain snapshots, no campaign dependencies."""
import argparse
import ctypes as c
import hashlib
from pathlib import Path
import sqlite3
import statistics
import struct
import sys
import time
import zlib

HERE = Path(__file__).resolve().parent
BUILD = HERE.parent/'build'
VERSION = 'C2.1'
W,H,STEP = 161,129,10
COUNT = W*H
RECORD = struct.Struct('<ii3H16B2x')
FIELDS = ('bed surface downstream area distance water ford slope flood soil woods stone '
          'sun travel home field access mill grove lookout shade').split()


def generate(seed,build=BUILD):
    if sys.byteorder!='little' or not 0<=seed<2**32:
        raise ValueError('expected little endian and uint32 seed')
    fn = c.CDLL(str(build/'landscape.so')).landscape
    fn.argtypes = [c.c_uint32,c.c_void_p,c.c_size_t]
    fn.restype = c.c_int
    data = c.create_string_buffer(COUNT*RECORD.size)
    if not fn(seed,data,len(data)):
        raise RuntimeError('terrain generation failed')
    return data.raw


def fields(data):
    if len(data)!=COUNT*RECORD.size:
        raise ValueError('incorrect snapshot size')
    return dict(zip(FIELDS,zip(*RECORD.iter_unpack(data))))


def sample(data,x,y):
    """Bilinear scalar sampling at arbitrary metres. Categorical data stays discrete."""
    if not (0<=x<=(W-1)*STEP and 0<=y<=(H-1)*STEP):
        raise ValueError('outside landscape')
    u,v=x/STEP,y/STEP
    a,b=min(int(u),W-2),min(int(v),H-2)
    i=b*W+a
    corners = [RECORD.unpack_from(data,k*RECORD.size) for k in (i,i+1,i+W,i+W+1)]
    nearest = RECORD.unpack_from(data,(round(v)*W+round(u))*RECORD.size)
    result = dict(zip(FIELDS,nearest))
    for j,key in enumerate(FIELDS):
        if key in ('downstream','area','water','ford'):
            continue
        nw,ne,sw,se = (row[j] for row in corners)
        result[key] = ((nw*(1-u+a)+ne*(u-a))*(1-v+b)+(sw*(1-u+a)+se*(u-a))*(v-b))
    if result['water']:
        for name in ('home','field','access','mill','grove','lookout'):
            result[name] = 0
    return result


def identity(seed,data):
    return hashlib.sha256(f'{VERSION}/{W}/{H}/{STEP}/{seed}/'.encode()+data).hexdigest()


def save(path,seed,data):
    if len(data)!=COUNT*RECORD.size or not 0<=seed<2**32:
        raise ValueError('invalid snapshot')
    key = identity(seed,data)
    db = sqlite3.connect(path)
    try:
        with db:
            db.execute('CREATE TABLE IF NOT EXISTS terrain(id TEXT PRIMARY KEY,version TEXT,seed INTEGER,body BLOB)')
            db.execute('INSERT OR IGNORE INTO terrain VALUES (?,?,?,?)',(key,VERSION,seed,zlib.compress(data)))
    finally:
        db.close()
    if load(path,key)!=(seed,data):
        raise ValueError('snapshot verification failed')
    return key


def load(path,key):
    db = sqlite3.connect(Path(path).resolve().as_uri()+'?mode=ro',uri=True)
    try:
        row = db.execute('SELECT version,seed,body FROM terrain WHERE id=?',(key,)).fetchone()
    finally:
        db.close()
    if not row or row[0]!=VERSION:
        raise ValueError('unknown snapshot or version')
    _,seed,body = row
    data = zlib.decompress(body)
    if len(data)!=COUNT*RECORD.size or identity(seed,data)!=key:
        raise ValueError('snapshot mismatch')
    return seed,data


def summary(data):
    f = fields(data)
    return dict(relief_m=(max(f['bed'])-min(f['bed']))/100,
                brook=f['water'].count(1),river=f['water'].count(2),pond=f['water'].count(3),
                ford=sum(f['ford']),wood_pct=100*sum(x>=65 for x in f['woods'])/COUNT,
                dry_home=sum(x>=50 for x in f['home']),field=sum(x>=45 for x in f['field']))


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--seeds',nargs='+',type=int,default=[0,1,2,3,4,42])
    parser.add_argument('--save',type=Path)
    parser.add_argument('--sweep',type=int)
    args = parser.parse_args()
    rows = []
    for seed in (range(args.sweep) if args.sweep else args.seeds):
        start = time.perf_counter()
        data = generate(seed)
        ms = 1000*(time.perf_counter()-start)
        rows.append(dict(**summary(data),ms=ms))
        if args.save:
            print(seed,save(args.save,seed,data))
        if not args.sweep:
            print(seed,{k:round(v,2) for k,v in rows[-1].items()})
    if args.sweep:
        for key in rows[0]:
            vals = [r[key] for r in rows]
            print(key,'min/median/max',*[round(f(vals),2) for f in (min,statistics.median,max)],'zero',vals.count(0))
