"""Validation against the packaged founding proposal."""
import heapq
import json
import sqlite3
import sys
import zlib
from refine import ROOT, W, IDS, inputs, approaches, footprint, run, plan

binary=sys.argv[1]
key,raw,env=inputs(7)
record=json.loads((ROOT/'founders.json').read_text())
assert record['terrain']==IDS[7] and record['oak']==[25.75,20.5]


def index(pair):
    return round(8*pair[0])+W*round(8*pair[1])


root=index(record['oak'])
dry=approaches(binary,raw,env,'scout')
cross=approaches(binary,raw,env,'cross')
assert sum(p[root]<=40000 for p in dry)==2
assert all(a[root]<=b[root] for a,b in zip(cross,dry))
for point in record['alternatives']:
    assert sum(p[index(point)]<=40000 for p in dry)<2
f=footprint(root,raw,env)
assert f['core']>=90 and f['usable']>=75 and 4<=f['shore']<=6
with sqlite3.connect((ROOT/'refined.sqlite').as_uri()+'?mode=ro',uri=True) as db:
    for name,mode in [('ordinary','mixed'),('wet','mixed-wet')]:
        proposal=record[name]
        pair=run(binary,raw,env,mode,root)
        saved,=db.execute('SELECT result FROM trials WHERE scenario=? AND parent=? ORDER BY rowid DESC',
                          (mode,key)).fetchone()
        assert zlib.decompress(saved)[224*root:224*(root+1)]==pair
        p=plan(pair,0,1)
        sites=list(map(index,proposal['homes']+proposal['fields']))
        assert len(set([root,*sites]))==22 and tuple(sites)==p[7:]
        assert p[4]==index(proposal['shore']) and p[5]==proposal['water_effort']

# Hold the ordinary layout fixed. Independently route at wet walking costs.
water=raw[16::20]
difficulty=env[11::12]
best={root:0}
queue=[(0,root)]
while queue:
    cost,i=heapq.heappop(queue)
    if cost!=best[i]:
        continue
    for dx in (-1,0,1):
        for dy in (-W,0,W):
            j=i+dx+dy
            if water[j] or water[i+dx] or water[i+dy]:
                continue
            step=(177 if dx and dy else 125)*(200+difficulty[i]+difficulty[j])//200
            if cost+step<=2200 and cost+step<best.get(j,9999):
                best[j]=cost+step
                heapq.heappush(queue,(cost+step,j))
for kind,limit,exposure in [('homes',850,50),('fields',2200,60)]:
    sites=list(map(index,record['ordinary'][kind]))
    assert all(best[j]<=limit and env[12*j+10]<exposure for j in sites)
    print(kind,'max wet effort',max(best[j] for j in sites))
assert best[index(record['ordinary']['shore'])]<=2200
print('Refined snapshot, approaches, footprint and fixed wet layout passed')
