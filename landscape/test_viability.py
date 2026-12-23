"""Independent graph check, plus small crossing fixtures."""
import heapq
import json
import sys
from viability import ROOT, Survey, N, W, RADII, delta, hypot

s=Survey(sys.argv[1])
data=json.loads((ROOT/'viability.json').read_text())
assert data['parent']==s.key and data['oak']==s.oak
assert len(s.cells)==7213 and len(s.good)==5680
assert data['bank'] in s.docks and not s.water[data['bank']]
assert all(s.env[12*i+10]>=50 for i in s.docks)


def oracle(k,wet=False,strict=False,radius=48):
    nodes={i for i in (s.good if strict else s.cells)
           if not s.water[i] and hypot(*delta(i,s.oak))<=radius}
    links=set(map(tuple,data['links'][:k]))
    costs={s.oak:0}
    q=[(0,s.oak)]
    while q:
        value,i=heapq.heappop(q)
        if value!=costs[i]:
            continue
        for d in (-1,1,-W,W,W+1,W-1,1-W,-1-W):
            j=i+d
            span=0
            if abs(d) in (1,W):
                length=125
                if s.water[j] in (1,2):
                    if k!=8 and (j,1 if abs(d)==1 else 2) not in links:
                        continue
                    span=100 if s.water[j]==1 else 300
                    j+=d
                    length=250
            else:
                length=177
                if i//W*W+j%W not in nodes or j//W*W+i%W not in nodes:
                    continue
            if j not in nodes:
                continue
            field=11 if wet else 6
            effort=value+span+length*(200+s.env[12*i+field]+s.env[12*j+field])//200
            if effort<costs.get(j,10**9):
                costs[j]=effort
                heapq.heappush(q,(effort,j))
    return costs


for k,r in enumerate(data['results']):
    costs=oracle(k)
    assert set(costs)==set(r['reached'])
    assert set(oracle(k,strict=True))==set(r['safe'])
    assert r['connected']==len(s.good.intersection(costs))
    assert r['counts']==[len(s.good.intersection(costs,ring)) for ring in s.rings]
    assert r['stages']==[len(s.good.intersection(oracle(k,radius=radius),ring))
                         for radius,ring in zip(RADII,s.rings)]
    for key,path,dist in [('cost','path',costs),('wetCost','wetPath',oracle(k,wet=True))]:
        assert dist[data['bank']]==r[key]
        assert r[path][0]==s.oak and r[path][-1]==data['bank']
        for i,j in zip(r[path],r[path][1:]):
            assert dist[i]<dist[j] and hypot(*delta(i,j))<=2
    if k:
        assert r['connected']>=data['results'][k-1]['connected']
assert data['results'][6]['stages'][1]<data['results'][7]['stages'][1]
assert s.assess(2,strict=True)['site'] is None

# A water barrier cannot be crossed diagonally or with a span in the wrong direction.
s.oak=N//2
terrain=bytearray(N*20)
s.env=bytes(N*12)
mid=s.oak+1
for kind in (1,2,3,4,5):
    for y in range(-4,5):
        terrain[(mid+y*W)*20+16]=kind
    s.raw=terrain
    for policy in [[],[(mid,2)],[(mid,1)],1,2]:
        costs,parents=s.walk(policy,radius=4)
        allowed=kind<=2 and (policy==[(mid,1)] or policy==2 or (policy==1 and kind==1))
        assert (parents[mid+1]>=0)==allowed
print('Nine connectivity scenarios, ring extents, wet walks and crossing fixtures passed')
