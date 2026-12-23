"""Fixed terrain and independent connectivity checks for the founding reach."""
from collections import deque
import json
import sqlite3
import subprocess
import sys
import zlib
from glade import ROOT, PROPOSAL, N, W, OAK, RECORD, generate, source, review, index

binary=sys.argv[1]
key,raw,env=source()
rx,ry=[round(x*8) for x in PROPOSAL['oak']]
records=json.loads((ROOT/'glade.json').read_text())
assert [r['seed'] for r in records]==[7,8,9]
assert len({r['id'] for r in records})==3
for r in records:
    with sqlite3.connect((ROOT/'glade.sqlite').as_uri()+'?mode=ro',uri=True) as db:
        parent,proposal,blob=db.execute('SELECT parent,proposal,data FROM glades WHERE id=?',(r['id'],)).fetchone()
    assert parent==key and json.loads(proposal)==PROPOSAL
    data=zlib.decompress(blob)
    assert generate(binary,raw,env,r['seed'])==data
    samples=list(RECORD.iter_unpack(data))
    for y in range(17):
        for x in range(17):
            i=25*(y*W+x)
            j=(ry-8+y)*W+rx-8+x
            assert data[i*20:i*20+4]==raw[j*20:j*20+4]
            assert samples[i][2]==raw[j*20+16]
    level=10**9
    previous=set()
    for y in range(W):
        strip=samples[y*W:(y+1)*W]
        channel={x for x,t in enumerate(strip) if t[2]}
        assert channel==set(range(min(channel),max(channel)+1))
        assert not previous or channel&previous
        previous=channel
        beds={strip[x][0] for x in channel}
        assert len(beds)==1 and min(beds)<=level
        level=min(beds)
        assert all(t[0]>level for t in strip if t[7])
    # Four-way land flood fill, independent of native least-effort walks.
    seen={OAK}
    queue=deque(seen)
    while queue:
        i=queue.popleft()
        for j in (i-1,i+1,i-W,i+W):
            if 0<=j<N and abs(j%W-i%W)<=1 and j not in seen and not samples[j][2]:
                seen.add(j)
                queue.append(j)
    assert seen=={i for i,t in enumerate(samples) if t[1]>=0}
    assert all(y*W in seen and y*W+W-1 not in seen for y in range(W))
    assert not samples[OAK][10]
    for i,t in enumerate(samples):
        if not t[10]:
            continue
        assert not t[2] and not t[7]
        for j in (i+1,i+W-1,i+W,i+W+1):
            if j<N and samples[j][10]:
                dx=50*(j%W-i%W)+samples[j][8]-t[8]
                dy=50*(j//W-i//W)+samples[j][9]-t[9]
                assert dx*dx+dy*dy>=35**2
    _,stats=review(data)
    assert all(r[k]==v for k,v in stats.items())
    areas=r['areas']
    assert [a['centre'] for a in areas]==[index(p) for k in ('homes','fields') for p in PROPOSAL['ordinary'][k]]
    assert all(a['reachable']==625 and a['open']<=a['gaps'] for a in areas)
    assert all(a['mature'] for a in areas[:7])
    for route in [r['waterPath']]+[a['path'] for a in areas]:
        assert route[0]==OAK
        for i,j in zip(route,route[1:]):
            assert max(abs(j%W-i%W),abs(j//W-i//W))==1
            assert i in seen and j in seen and i//W*W+j%W in seen and j//W*W+i%W in seen
    print(r['seed'],'289 anchors, banks, brook, spacing, reachability and replay passed')
bad=bytearray(raw)
bad[((ry-8)*W+rx)*20+16]=1
assert subprocess.run([binary,str(rx),str(ry),'7'],input=bad+env,stdout=subprocess.PIPE).returncode==3
