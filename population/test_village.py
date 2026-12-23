from heapq import heappush, heappop
from pathlib import Path
import sys
import unittest

from village import BUILD, CENTRE, SIZE, N, Village, Routes, paired

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


def distances(roads,kind,source):
    graph = [[] for _ in range(SIZE)]
    for (u,v),cost in roads.items():
        if cost[kind]:
            graph[u].append((v,cost[kind]))
            graph[v].append((u,cost[kind]))
    best = [float('inf')]*SIZE
    queue = [(0,source)]
    while queue:
        cost,u = heappop(queue)
        if cost>=best[u]:
            continue
        best[u] = cost
        for v,step in graph[u]:
            heappush(queue,(cost+step,v))
    return best


class VillageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.a,cls.b,cls.rows,_ = paired(42,ROOT)

    def test_matched_land_and_routes(self):
        a,b = self.a,self.b
        self.assertEqual(b.roads,a.roads|{CENTRE:(60,50)})
        self.assertEqual((a.job,a.homes,a.work),(b.job,b.homes,b.work))
        self.assertEqual(len(set(a.work+a.homes)),155)
        for v in (a,b):
            for kind,routes in enumerate((v.walk,v.cart)):
                for u in range(SIZE):
                    d = distances(v.roads,kind,u)
                    self.assertEqual(d,routes.dist[u*SIZE:(u+1)*SIZE])
                    for target in range(SIZE):
                        if u==target:
                            continue
                        x = routes.next[u*SIZE+target]
                        step = v.roads[min(x,u),max(x,u)][kind]
                        self.assertGreater(step,0)
                        self.assertEqual(step+routes.cost(x,target),d[target])
        self.assertEqual((a.walk.cost(103,105),b.walk.cost(103,105)),(315,90))
        self.assertGreater(a.cart.cost(167,168),a.walk.cost(167,168))
        self.assertEqual((a.yards[0],b.yards[0]),(12,102))
        with self.assertRaises(ValueError):
            Routes(a.t.p.lib,{},0)

    def test_conservation_and_flow(self):
        for v in (self.a,self.b):
            self.assertEqual(sum(v.fees),v.t.fees)
            self.assertEqual(sum(v.trips.values()),N*v.t.days-sum(v.t.accounts[1::4])+sum(v.visits))
            self.assertNotIn((167,168),v.paths[1])
            for i in range(N):
                for slot in range(5):
                    offset = 3*(5*i+slot)
                    _,seller,venue = v.t.visits[offset:offset+3]
                    self.assertNotEqual(i,seller)
                    self.assertEqual(v.job[seller],v.work[venue-1])
            self.assertTrue(v.contacts)
        self.assertEqual(self.a.paths[0][CENTRE],0)
        self.assertGreater(self.b.paths[0][CENTRE],0)

    def test_determinism_layout_and_venue(self):
        a,b = [Village(3,True,ROOT,wide=w,days=12) for w in (0,1)]
        for v in (a,b):
            for day in range(12):
                v.t.step()
                for i,met in enumerate(v.t.meetings[day*N:(day+1)*N]):
                    if not met:
                        continue
                    j = i//128*128+met-1
                    self.assertEqual(v.venue[i][v.t.actions[i]-1],v.venue[j][v.t.actions[j]-1])
            v.t.validate()
        self.assertEqual(bytes(a.t.meetings),bytes(b.t.meetings))
        self.assertEqual(bytes(a.t.accounts),bytes(b.t.accounts))
        self.assertEqual(bytes(a.t.data),bytes(b.t.data))


if __name__=='__main__':
    unittest.main()
