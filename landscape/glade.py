"""C2b.5: refine one linked reach around a saved founding proposal."""
import base64
import hashlib
import json
import math
import sqlite3
import struct
import subprocess
import sys
import zlib
from founding import ROOT, IDS, W, N, inputs

RECORD=struct.Struct('<ii6BbbB3x')
OAK=N//2
PROPOSAL=json.loads((ROOT/'founders.json').read_text())
VERSION='C2b.5/1'


def source():
    if sys.byteorder!='little' or IDS[PROPOSAL['seed']]!=PROPOSAL['terrain']:
        raise ValueError('expected little endian and pinned founder terrain')
    return inputs(PROPOSAL['seed'])


def generate(binary,raw,env,seed):
    args=[str(round(k*8)) for k in PROPOSAL['oak']]
    data=subprocess.check_output([binary,*args,str(seed)],input=raw+env)
    if len(data)!=N*RECORD.size:
        raise ValueError('bad survey length')
    return data


def index(pair):
    x,y=[round(200*(v-o)) for v,o in zip(pair,PROPOSAL['oak'])]
    if max(abs(x),abs(y))>200:
        raise ValueError('outside crop')
    return OAK+x+y*W


def dist(i,j):
    return 5*math.hypot(i%W-j%W,i//W-j//W)


def trace(samples,i):
    route=[i]
    while i!=OAK:
        i=samples[i][1]
        if i<0 or len(route)>N:
            raise ValueError('unreachable founder target')
        route.append(i)
    return route[::-1]


def review(data):
    samples=list(RECORD.iter_unpack(data))
    # One mask for the whole reach, including crowns just outside each plot.
    shaded=bytearray(N)
    for i,t in enumerate(samples):
        tx,ty,r=t[8:11]
        if not r:
            continue
        for x in range(-1,2):
            for y in range(-1,2):
                j=i+x+y*W
                if 0<=j<N and abs(j%W-i%W)<=1 and (50*x-tx)**2+(50*y-ty)**2<=r*r:
                    shaded[j]=1
    areas=[]
    for kind in ('homes','fields'):
        for n,pair in enumerate(PROPOSAL['ordinary'][kind]):
            centre=index(pair)
            cells=[centre+dx+dy*W for dx in range(-12,13) for dy in range(-12,13)]
            land=[i for i in cells if samples[i][1]>=0]
            trees=[i for i in land if samples[i][10]]
            large=[i for i in trees if samples[i][10]>=50 and samples[i][4]>=65]
            # Local canopy is a tendency. Reject samples under an actual crown.
            gaps=[i for i in land if not shaded[i] and not samples[i][7]]
            clearing=[i for i in gaps if samples[i][3]<40]
            areas.append(dict(name=('H' if kind=='homes' else 'F')+str(n+1),
                              centre=centre,reachable=len(land),trees=len(trees),
                              mature=len(large),open=len(clearing),gaps=len(gaps),path=trace(samples,centre)))
    shore=index(PROPOSAL['ordinary']['shore'])
    bank=min((i for i,t in enumerate(samples) if t[1]>=0 and
              any(0<=j<N and abs(j%W-i%W)<=1 and samples[j][2] for j in (i-1,i+1,i-W,i+W))),
             key=lambda i:dist(i,shore))
    path=trace(samples,bank)
    return shaded,dict(areas=areas,bank=bank,waterPath=path,walk=round(sum(dist(a,b) for a,b in zip(path,path[1:]))),
                treeCount=sum(t[10]>0 for t in samples),water=sum(t[2] for t in samples))


def build(binary):
    key,raw,env=source()
    records=[]
    with sqlite3.connect(ROOT/'glade.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS glades(id TEXT PRIMARY KEY, parent TEXT, seed INTEGER, proposal TEXT, data BLOB)')
        for seed in (7,8,9):
            data=generate(binary,raw,env,seed)
            metadata=json.dumps(PROPOSAL,sort_keys=True)
            digest=hashlib.sha256((VERSION+key+str(seed)+metadata).encode()+data).hexdigest()
            db.execute('INSERT OR IGNORE INTO glades VALUES(?,?,?,?,?)',
                       (digest,key,seed,metadata,zlib.compress(data,1)))
            saved,=db.execute('SELECT data FROM glades WHERE id=?',(digest,)).fetchone()
            if zlib.decompress(saved)!=data:
                raise ValueError('snapshot mismatch')
            shaded,stats=review(data)
            rec=dict(stats,id=digest,seed=seed)
            records.append(rec)
            print(seed,rec['treeCount'],'trees',rec['walk'],'m walk, large mature trees',
                  [a['mature'] for a in rec['areas'][:7]],'open %',
                  [round(100*a['open']/625) for a in rec['areas'][7:]])
    (ROOT/'glade.json').write_text(json.dumps(records,separators=(',',':')))
    with sqlite3.connect((ROOT/'glade.sqlite').as_uri()+'?mode=ro',uri=True) as db:
        for rec in records:
            blob,=db.execute('SELECT data FROM glades WHERE id=?',(rec['id'],)).fetchone()
            data=zlib.decompress(blob)
            shaded,_=review(data)
            compact=bytearray()
            for z,parent,*attrs in RECORD.iter_unpack(data):
                compact.extend(struct.pack('<h6BbbB',z,*attrs))
            compact.extend(shaded)
            rec['raw']=base64.b64encode(compact).decode()
    template=(ROOT/'glade_template.html').read_text()
    (ROOT/'glade.html').write_text(template.replace('__GLADE__',json.dumps(dict(oak=PROPOSAL['oak'],maps=records))))


if __name__=='__main__':
    build(sys.argv[1])
