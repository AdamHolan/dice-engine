"""C2b.3 paired site search on frozen regional surfaces."""
import base64
import hashlib
import json
import sqlite3
from contextlib import closing
import struct
import subprocess
import sys
import zlib
from environment import IDS, ROOT, N, W, STRIDE, surface

PLAN = struct.Struct('=4f24i')
HABITAT = 'C2b.2/1'
POINTS = {'A':192*W+200,'B':190*W+210,'Edge':188*W+203}


def inputs(seed):
    with closing(sqlite3.connect((ROOT/'habitats.sqlite').as_uri()+'?mode=ro',uri=True)) as db:
        (key,blob), = db.execute('SELECT id,data FROM habitats WHERE terrain=? AND version=?',
                                 (IDS[seed],HABITAT)).fetchall()
    env = zlib.decompress(blob)
    if len(env)!=N*STRIDE or hashlib.sha256((HABITAT+IDS[seed]).encode()+env).hexdigest()!=key:
        raise ValueError('pinned habitat mismatch')
    return key,surface(seed),env


def run(binary,raw,env,weather,root=None):
    cmd=[binary,weather]
    if root is not None:
        cmd.append(str(root))
    result=subprocess.check_output(cmd,input=raw+env)
    if len(result)!=PLAN.size*2*(N if root is None else 1):
        raise ValueError('wrong plan array length')
    return result


def plan(data,i,m):
    return PLAN.unpack_from(data,(2*i+m)*PLAN.size)


def coords(i):
    return (i%W/8,i//W/8)


def report(data,m):
    scores=[plan(data,i,m)[0] for i in range(N)]
    order=sorted((i for i,v in enumerate(scores) if v),key=scores.__getitem__,reverse=True)
    winner=order[0]
    print(len(order),'feasible')
    for name,i in dict(POINTS,Best=winner).items():
        p=plan(data,i,m)
        print(name,coords(i),[round(x,2) for x in p[:4]],'water',p[5],'adapt',p[6],
              'rank',1+sum(s>scores[i] for s in scores) if scores[i] else '-')
    return dict(best=winner,count=len(order),scores=scores)


# Browser record: score in hundredths, access effort, adaptation bit mask,
# then 22 pairs of signed cell offsets (shore, seven homes, fourteen fields).
PACK=struct.Struct('<HHB44b')


def encode(b):
    return base64.b64encode(b).decode()


def survey(data,m,raw,env):
    info=report(data,m)
    scores=info.pop('scores')
    local=max((i for i in range(N) if (i%W-200)**2+(i//W-192)**2<=24**2),
              key=scores.__getitem__)
    print('Best within 3 km of A',coords(local),round(scores[local],2))
    # Hold feasibility and assignments fixed while varying the convenience bonus.
    for bonus in (7.5,0):
        def adjusted(i):
            return scores[i]-(15-bonus)*(1-plan(data,i,m)[5]/2200)
        adjusted_best=max(range(N),key=adjusted)
        nearby=max((i for i in range(N) if (i%W-200)**2+(i//W-192)**2<=24**2),key=adjusted)
        print('Bank bonus',bonus,'regional',coords(adjusted_best),'local',coords(nearby),
              'A/B/Edge',*[round(adjusted(i),2) for i in POINTS.values()])
    return dict(info,local=local,packed=pack_plans(data,m,raw,env,scores))


def pack_plans(data,m,raw,env,scores):
    out=bytearray()
    for i,s in enumerate(scores):
        if not s:
            out.extend(b'\0\0')
            continue
        p=plan(data,i,m)
        mask=0
        if m:
            for j,h in enumerate(p[7:14]):
                if raw[h*20+17]>=50 and env[h*12+2]>=60:
                    mask |= 1<<j
        assert mask.bit_count()==p[6]
        offsets=[]
        for site in (p[4],*p[7:]):
            offsets.extend([site%W-i%W,site//W-i//W])
        out.extend(PACK.pack(round(s*100),p[5],mask,*offsets))
    return encode(out)


def main(binary):
    key,raw,env=inputs(7)
    maps=[]
    with sqlite3.connect(ROOT/'founding.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS runs(id TEXT PRIMARY KEY,parent TEXT,weather TEXT,plans BLOB)')
        for weather in ('normal','wet'):
            data=run(binary,raw,env,weather)
            digest=hashlib.sha256(('C2b.3/'+key+weather).encode()+data).hexdigest()
            db.execute('INSERT OR IGNORE INTO runs VALUES(?,?,?,?)',
                       (digest,key,weather,zlib.compress(data,1)))
            saved,=db.execute('SELECT plans FROM runs WHERE id=?',(digest,)).fetchone()
            if zlib.decompress(saved)!=data:
                raise ValueError('plan mismatch')
            for m in range(2):
                print(weather,'adapt' if m else 'grow')
                maps.append(dict(survey(data,m,raw,env),id=digest))
    payload=dict(maps=maps,points=POINTS,parent=key,land=encode(raw[16::20]+raw[17::20]+env[7::12]))
    template=(ROOT/'founding_template.html').read_text()
    (ROOT/'founding.html').write_text(template.replace('__SURVEY__',json.dumps(payload)))


if __name__=='__main__':
    main(sys.argv[1])
