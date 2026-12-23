"""C2b.6. Compare reachable cultivation on pinned founding surveys."""
import base64
from collections import Counter
from contextlib import closing
import hashlib
import json
import sqlite3
import struct
import subprocess
import sys
import zlib
from glade import PROPOSAL, ROOT, OAK, W, N, VERSION, index, source

CELL=struct.Struct('<II4B')
NONE,OPEN,GAP,SHADE,TRUNK=range(5)
FIELD=2
LIMIT=14*625
SURVEYS=json.loads((ROOT/'glade.json').read_text())


def load(record):
    with closing(sqlite3.connect((ROOT/'glade.sqlite').as_uri()+'?mode=ro',uri=True)) as db:
        key,seed,proposal,blob=db.execute('SELECT parent,seed,proposal,data FROM glades WHERE id=?',
                                         (record['id'],)).fetchone()
    data=zlib.decompress(blob)
    digest=hashlib.sha256((VERSION+key+str(seed)+proposal).encode()+data).hexdigest()
    if (digest!=record['id'] or seed!=record['seed'] or json.loads(proposal)!=PROPOSAL
        or key!=source()[0] or len(data)!=N*20):
        raise ValueError('glade archive mismatch')
    return data


def zones():
    z=bytearray(N)
    placed=PROPOSAL['ordinary']
    for group,points in [(1,[PROPOSAL['oak'],*placed['homes']]),(FIELD,placed['fields'])]:
        for pt in points:
            i=index(pt)
            for dy in range(-12,13):
                for dx in range(-12,13):
                    j=i+dy*W+dx
                    if z[j]:
                        raise ValueError('overlapping proposal')
                    z[j]=group
    return z


def run(binary,data):
    result=subprocess.check_output([binary],input=data+zones())
    if len(result)!=N*CELL.size:
        raise ValueError('short output')
    return result


def patches(cells,local=False,radius=2000):
    # Recompute when clipping a patch to the trial boundary splits it.
    available={i for i,(walk,_,before,_,_,zone) in enumerate(cells)
               if before==OPEN and walk<=radius and (not local or zone==FIELD)}
    return connected(available)


def connected(available):
    groups=[]
    for i in sorted(available):
        if i not in available:
            continue
        available.remove(i)
        group=[i]
        for j in group:
            for k in (j-1,j+1,j-W,j+W):
                if k in available and abs(j%W-k%W)<=1:
                    available.remove(k)
                    group.append(k)
        groups.append(group)
    return sorted(groups,key=lambda a:-len(a))


def interiors(group):
    # Remove a one-sample margin around the boundary and interior obstacles.
    points=set(group)
    return connected({i for i in points if 0<i%W<W-1 and all(
        i+dx+dy in points for dx in (-1,0,1) for dy in (-W,0,W))})


RADII=(750,1000,1250,1500)
MINIMUM=40
NAMES=['Reserved clearings','Woodland plots','Selective thinning','Nearby clearings','Mixed cultivation']


def measures(cells,slots,cut=0):
    counts=Counter(kind for i,kind in slots)
    n=len(slots)
    return dict(counts=[counts[k] for k in (OPEN,GAP,SHADE)],cut=cut,
                walk=round(sum(cells[i][0] for i,k in slots)/n) if n else None,
                far=max((cells[i][0] for i,k in slots),default=0))


def trial(cells,radius):
    groups=[g for g in patches(cells,radius=radius) if len(g)>=MINIMUM]
    allowed={i for g in groups for i in g}
    local=[i for i,c in enumerate(cells) if c[5]==FIELD]
    initial={i for g in patches(cells,True) if len(g)>=MINIMUM for i in g}
    woods=[(i,cells[i][2]) for i in local if OPEN<=cells[i][2]<=SHADE]
    thin=[(i,cells[i][3]) for i in local if OPEN<=cells[i][3]<=SHADE]
    nearby=[(i,OPEN) for i in sorted(allowed)]
    if len(nearby)>LIMIT:
        raise ValueError('review larger survey before exceeding area cap')
    # Prefer lighter gaps, then shorter walks. Keep the same maximum worked
    # area as the fourteen reservations, with no crop on a trunk sample.
    extra=sorted(((i,k) for i,k in woods if i not in allowed),
                 key=lambda pair:(pair[1],cells[pair[0]][0],pair[0]))
    hybrid=nearby+extra[:LIMIT-len(nearby)]
    options=[[(i,OPEN) for i in sorted(initial)],woods,thin,nearby,hybrid]
    results=[]
    for k,slots in enumerate(options):
        slots.sort(key=lambda p:(p[1],cells[p[0]][0],p[0]))
        rec=measures(cells,slots,sum(c[4] for c in cells) if k==2 else 0)
        rec['small']=measures(cells,slots[:4800],rec['cut'])
        rec['mask']=base64.b64encode(b''.join(struct.pack('<IB',i,t) for i,t in slots)).decode()
        results.append(rec)
    return groups,results


def summarize(record,data,result):
    cells=list(CELL.iter_unpack(result))
    local=patches(cells,True)
    print('detail',record['seed'],'largest local patch (ha)',max(map(len,local),default=0)/400)
    components=Counter(c[1] for c in cells if c[1])
    summary=dict(id=record['id'],seed=record['seed'],localMax=max(map(len,local),default=0),
                 components=len(components),largest=max(components.values(),default=0),trials=[])
    for radius in RADII:
        groups,results=trial(cells,radius)
        largest=groups[0]
        x=sum(i%W for i in largest)/len(largest)
        y=sum(i//W for i in largest)/len(largest)
        cores=interiors(largest)
        centre=min(cores[0] if cores else largest,key=lambda i:(i%W-x)**2+(i//W-y)**2)
        route=[centre]
        while route[-1]!=OAK:
            route.append(struct.unpack_from('<i',data,route[-1]*20+4)[0])
        summary['trials'].append(dict(radius=radius,options=results,largest=len(largest),
                                      patches=len(groups),route=route,core=cores[0] if cores else [],pieces=len(cores)))
        if radius==1000:
            for name,m in zip(NAMES,results):
                area=sum(a*b for a,b in zip(m['counts'],(1,.65,.3)))/400
                print(name,m['counts'],'walk',m['walk'],'cuts',m['cut'],'equiv',round(area,2),
                      'break even',round(85/area,2) if area else None)
    return summary


def main(binary):
    report=[]
    display=[]
    with sqlite3.connect(ROOT/'subsistence.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS runs(id TEXT PRIMARY KEY,parent TEXT,result BLOB)')
        for record in SURVEYS:
            data=load(record)
            result=run(binary,data)
            key=hashlib.sha256(b'C2b.6/1'+record['id'].encode()+result).hexdigest()
            db.execute('INSERT OR IGNORE INTO runs VALUES(?,?,?)',(key,record['id'],zlib.compress(result)))
            saved,=db.execute('SELECT result FROM runs WHERE id=?',(key,)).fetchone()
            if zlib.decompress(saved)!=result:
                raise ValueError('archive mismatch')
            summary=summarize(record,data,result)
            summary['snapshot']=key
            report.append(summary)
            display.append(base64.b64encode(data[8::20]+data[9::20]+result[10::12]+result[11::12]).decode())
    compact=json.loads(json.dumps(report))
    for r in compact:
        for t in r['trials']:
            for m in t['options']:
                del m['mask']
    (ROOT/'subsistence.json').write_text(json.dumps(compact,indent=1))
    payload=dict(names=NAMES,maps=report,display=display)
    html=(ROOT/'subsistence_template.html').read_text().replace('__TRIALS__',json.dumps(payload,separators=(',',':')))
    (ROOT/'subsistence.html').write_text(html)


if __name__=='__main__':
    main(sys.argv[1])
