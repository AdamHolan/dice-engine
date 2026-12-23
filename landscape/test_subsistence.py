"""Independent cover reconstruction, search limits and allocation checks."""
from subsistence import (ROOT, SURVEYS, CELL, load, run, zones, W, N, OAK, FIELD,
                         OPEN, TRUNK, patches, interiors, trial, RADII, LIMIT)
from glade import review
from collections import Counter
import sys
import json
import sqlite3
import zlib
import base64
import struct
import hashlib

binary=sys.argv[1]
assert not interiors([0,1,W,W+1])
reports=json.loads((ROOT/'subsistence.json').read_text())
assert len(reports)==len(SURVEYS)==3
for record,report in zip(SURVEYS,reports):
    data=load(record)
    result=run(binary,data)
    assert result==run(binary,data)
    with sqlite3.connect((ROOT/'subsistence.sqlite').as_uri()+'?mode=ro',uri=True) as db:
        parent,saved=db.execute('SELECT parent,result FROM runs WHERE id=?',(report['snapshot'],)).fetchone()
    assert parent==record['id'] and zlib.decompress(saved)==result
    assert hashlib.sha256(b'C2b.6/1'+parent.encode()+result).hexdigest()==report['snapshot']
    cells=list(CELL.iter_unpack(result))
    z=zones()
    assert z.count(2)==LIMIT and z[OAK]==1
    # The earlier glade mask tests projected crowns only. A small offset
    # tree may leave its sample centre uncovered, but still occupies the cell.
    original,_=review(data)
    occupied=sum(c[2]==TRUNK and c[5]==FIELD and not original[i] and data[i*20+9]<40
                 for i,c in enumerate(cells))
    assert sum(c[2]==OPEN and c[5]==FIELD for c in cells)+occupied==sum(a['open'] for a in record['areas'][7:])
    assert sorted(len(g) for g in patches(cells,radius=99999))==sorted(
        Counter(c[1] for c in cells if c[1]).values())
    assert sum(c[4] for c in cells)<=sum(a['trees'] for a in record['areas'][7:])//10
    after=bytearray(data)
    for i,c in enumerate(cells):
        if c[4]:
            assert c[5]==FIELD and c[2]==TRUNK and data[i*20+10]<65 and data[i*20+16]<50
            after[20*i+16]=0
        assert c[5]==z[i]
        if c[2]:
            assert z[i]!=1 and not data[20*i+8] and not data[20*i+13]
    cover,_=review(after)
    assert all(c[3]==(TRUNK if after[i*20+16] else 3 if cover[i] else 1 if after[i*20+9]<40 else 2)
               for i,c in enumerate(cells) if c[2])
    previous=0
    for radius,t in zip(RADII,report['trials']):
        groups,options=trial(cells,radius)
        assert len(groups[0])==t['largest'] and t['route'][0] in groups[0] and t['route'][-1]==OAK
        assert t['core']==interiors(groups[0])[0]
        area=sum(map(len,groups))
        assert area>=previous
        previous=area
        for k,m in enumerate(options):
            slots=list(struct.iter_unpack('<IB',base64.b64decode(m.pop('mask'))))
            assert m==t['options'][k]
            assert len(slots)==len(set(i for i,_ in slots))<=LIMIT
            assert sum(m['small']['counts'])==min(4800,len(slots))
            assert all(kind==cells[i][3 if k==2 else 2] and kind in (1,2,3) for i,kind in slots)
            assert all(z[i]==FIELD or k>=3 and cells[i][0]<=radius for i,kind in slots)
            if k==3:
                assert len(slots)==area and all(cells[i][0]<=radius for i,kind in slots)
    print(record['seed'],'cover, patches, projections, thinning, limits and replay passed')
