"""Replay C3 and independently verify access on the final occupied terrain."""
import hashlib
import heapq
import json
import sqlite3
import sys
from pathlib import Path
import settlement as s


def verify(world, run):
    w,h,m=world['w'],world['h'],world['metres']
    blocked={i for i,v in enumerate(world['water']) if v}
    friction=world['friction']
    for row in run['history']:
        site=row['site']
        patch=set(row['footprint'])
        assert site>=0 and site in patch and world['quality'][site]
        assert patch.isdisjoint(blocked | world['reserved'] | {world['bank']})
        blocked.update(patch)
        assert row['considered']>row['unsuitable']+row['conflicts']+row['disconnected']

    def edges(i):
        y,x=divmod(i,w)
        for dy in (-1,0,1):
            for dx in (-1,0,1):
                if not (0<=x+dx<w and 0<=y+dy<h) or not (dx or dy):
                    continue
                j=i+dy*w+dx
                if j in blocked or i+dx in blocked or i+dy*w in blocked:
                    continue
                cm=m*(141 if dx and dy else 100)
                yield j,cm,cm*(200+friction[i]+friction[j])//200

    for r in run['history']:
        start=r['door']
        assert start not in blocked
        pending=set(r['targets'])
        assert len(pending)==len(r['routes'])==3
        best={start:0}
        queue=[(0,start)]
        while pending:
            cost,i=heapq.heappop(queue)
            if cost!=best[i]:
                continue
            pending.discard(i)
            for j,_,weight in edges(i):
                if cost+weight<best.get(j,float('inf')):
                    best[j]=cost+weight
                    heapq.heappush(queue,(cost+weight,j))
        for target,route in zip(r['targets'],r['routes']):
            path=route['path']
            assert path[0]==start and path[-1]==target==route['to']
            length=effort=0
            for a,b in zip(path,path[1:]):
                cm,weight=next((d,e) for j,d,e in edges(a) if j==b)
                length+=cm
                effort+=weight
            assert length==route['cm'] and effort==route['effort']==best[target]


def parents():
    return [hashlib.sha256((s.ROOT/name).read_bytes()).digest()
            for name in ('glade.sqlite','snapshots.sqlite')]


before=parents()
fn=s.library(Path(sys.argv[1]))
records=json.loads((s.ROOT/'settlement.json').read_text())
assert len(records)==4
with sqlite3.connect((s.ROOT/'settlement.sqlite').as_uri()+'?mode=ro',uri=True) as db:
    for rec,source in zip(records,[*s.subsistence.SURVEYS,None],strict=True):
        world=s.woods(source) if source else s.generic()
        key=rec.pop('id')
        saved,parent=db.execute('SELECT result,parent FROM trials WHERE id=?',(key,)).fetchone()
        assert parent==world['parent'] and hashlib.sha256(saved.encode()).hexdigest()==key
        assert json.loads(saved)==rec==json.loads(json.dumps(s.experiment(fn,world)))
        assert [i for g in rec['roster'] for i in range(g['start'],g['end'])]==list(range(85 if source else 43))
        ids=[g['id'] for g in rec['roster']]
        for run,order in zip(rec['runs'],[ids,ids[::-1]],strict=True):
            assert [r['id'] for r in run['history']]==order
            verify(world,run)
assert before==parents()
print('C3 replay, membership, isolation and final shortest walks passed')

# A flooded column splits a single eligible home from the only destination.
tiles=(s.Tile*25)()
tiles[11].quality=100
for i in range(2,25,5):
    tiles[i].blocked=1
out=s.Result()
assert fn(5,5,1,tiles,0,11,0,1,(s.I*1)(14),(s.I*1)(1),(s.I*25)(),s.c.byref(out))
assert out.site==-1 and out.disconnected==1
