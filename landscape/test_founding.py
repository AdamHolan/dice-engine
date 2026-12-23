"""Check saved runs plus independent shortest paths and a blocked approach."""
import heapq
import unittest
from founding import (PLAN, ROOT, N, W, POINTS, inputs, run, plan,
                      hashlib, sqlite3, sys, zlib)

binary=sys.argv.pop()
key,raw,env=inputs(7)
water=raw[16::20]


def walk(start,wet):
    difficulty=env[11 if wet else 6::12]
    best={start:0}
    queue=[(0,start)]
    bank=9999
    while queue:
        d,i=heapq.heappop(queue)
        if d!=best[i]:
            continue
        for a in (-1,0,1):
            for b in (-W,0,W):
                j=i+a+b
                if not 0<=j<N or abs(j%W-i%W)>1:
                    continue
                if a and b and (water[i+a] or water[i+b]):
                    continue
                if water[j]:
                    if water[j]!=5 and not (a and b):
                        bank=min(bank,d)
                    continue
                cost=d+(177 if a and b else 125)*(200+difficulty[i]+difficulty[j])//200
                if cost<=2200 and cost<best.get(j,9999):
                    best[j]=cost
                    heapq.heappush(queue,(cost,j))
    return best,bank


class Founding(unittest.TestCase):
    def test_saved(self):
        with sqlite3.connect((ROOT/'founding.sqlite').as_uri()+'?mode=ro',uri=True) as db:
            for weather in ('normal','wet'):
                digest,blob=db.execute('SELECT id,plans FROM runs WHERE parent=? AND weather=? ORDER BY rowid DESC',
                                       (key,weather)).fetchone()
                data=zlib.decompress(blob)
                self.assertEqual(digest,hashlib.sha256(('C2b.3/'+key+weather).encode()+data).hexdigest())
                self.assertEqual(len(data),N*2*PLAN.size)
                winners=[max(range(N),key=lambda i:plan(data,i,m)[0]) for m in (0,1)]
                for i in range(N):
                    for m in (0,1):
                        p=plan(data,i,m)
                        if p[0]:
                            assert not water[i] and len(set(p[7:])|{i})==22
                            assert all(not water[j] for j in p[7:])
                            assert 0<=p[6]<=7*m and p[5]<=2200
                for i in [*POINTS.values(),204*W+195,*winners]:
                    pair=run(binary,raw,env,weather,i)
                    self.assertEqual(pair,data[224*i:224*(i+1)])
                    distance,bank=walk(i,weather=='wet')
                    for m in (0,1):
                        p=plan(pair,0,m)
                        self.assertGreater(p[0],0)
                        self.assertEqual(distance[p[4]],bank)
                        self.assertEqual(p[5],bank)
                        self.assertTrue(all(distance[j]<=850 for j in p[7:14]))
                        self.assertTrue(all(distance[j]<=2200 for j in p[14:]))

    def test_disconnected(self):
        i=POINTS['A']
        blocked=bytearray(raw)
        for j in (i-1,i+1,i-W,i+W):
            blocked[20*j+16]=5
        self.assertEqual(run(binary,blocked,env,'normal',i),bytes(224))

    def test_second_landscape(self):
        _,other,hab=inputs(1)
        i=next(i for i in range(W,N-W) if other[20*i+16]==4)
        self.assertEqual(run(binary,other,hab,'normal',i),bytes(224))
        dry=next(i for i in range(W*200,W*220) if not other[20*i+16] and hab[i*12+3]<30
                 and other[20*i+19]<25 and other[20*(i+1)+16] in (1,2))
        self.assertGreater(plan(run(binary,other,hab,'normal',dry),0,0)[0],0)


if __name__=='__main__':
    unittest.main()
