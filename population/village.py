"""C1. Matched canal village. Run after make population, no campaign I/O."""
import argparse
import ctypes as c
from collections import Counter
from random import Random
from statistics import median
from time import perf_counter

from compact import Memory, BUILD, U, V
from projects import TERMS

W,H,N = 16,12,512
SIZE = W*H
SITES = ('Archive','Trailhead','Lecture hall','North kitchen','Garden','South kitchen')
CENTRE = (6*W+7,6*W+8)


def east(node):
    return node%W>=8


def landscape(seed):
    # Frontage nodes are 40 m apart. Keep a road along both canal banks.
    rng = Random(seed)
    roads = {}
    for u in range(SIZE):
        x,y = u%W,u//W
        if x<15 and x!=7:
            roads[u,u+1] = (30,22)
        if y<11:
            if x in (0,3,7,8,12,15) or rng.random()<0.18:
                roads[u,u+W] = (30,22)
            elif rng.random()<0.3:
                roads[u,u+W] = (36,0)
    roads[23,24] = (60,50)
    roads[167,168] = (45,0)
    # Reserve service frontages and two supply yards, then assign the
    # remaining workplaces and one plot per four-person household.
    fixed = [105,162,69,38,45,138,102,12]
    plots = [i for i in range(SIZE) if i not in fixed]
    rng.shuffle(plots)
    return roads,fixed+plots[:19],plots[19:147]


class Routes:
    def __init__(self,lib,roads,kind):
        self.dist = (U*(SIZE*SIZE))()
        self.next = (U*(SIZE*SIZE))()
        for (a,b),times in roads.items():
            self.dist[a*SIZE+b] = self.dist[b*SIZE+a] = times[kind]
        fn = lib.village_routes
        fn.argtypes = [V,V,U]
        fn.restype = c.c_int
        start = perf_counter()
        if not fn(self.dist,self.next,SIZE):
            raise ValueError('invalid graph')
        self.ms = 1000*(perf_counter()-start)
        if max(self.next)>=SIZE:
            raise ValueError('unreachable frontage')

    def cost(self,a,b):
        return self.dist[a*SIZE+b]

    def path(self,a,b):
        nodes = [a]
        while a!=b:
            a = self.next[a*SIZE+b]
            nodes.append(a)
            if len(nodes)>SIZE:
                raise ValueError('route cycle')
        return nodes


class Village:
    def __init__(self,seed,bridge,build=BUILD,wide=0,days=60):
        t = self.t = Memory(N,seed,'pack4',days,build=build,wide=wide)
        p = t.p
        self.roads,self.work,self.homes = landscape(seed)
        if bridge:
            self.roads[CENTRE] = (60,50)
        self.walk,self.cart = [Routes(p.lib,self.roads,k) for k in (0,1)]
        start = perf_counter()
        jobs = p.data[1::p.size//4]
        # Assign the eight busiest existing workplaces to the service lots.
        ranked = sorted(range(len(self.work)),key=lambda j:(-jobs.count(j),j))
        self.job = [self.work[ranked.index(j)] for j in jobs]
        staff = [[i for i,j in enumerate(jobs) if j==g] for g in ranked[:6]]
        self.yards = [min(self.work[6:8],key=lambda y:self.cart.cost(y,v)) for v in self.work[:6]]
        self.venue = []
        t.visits = (U*(N*5*3))()
        for i in range(N):
            h = self.homes[i//4]
            kitchen = min((3,5),key=lambda j:self.walk.cost(h,self.work[j]))
            choices = (0,1,2,kitchen,4)
            self.venue.append(choices)
            for slot,j in enumerate(choices):
                # One utility point per four minutes round trip. Same
                # household costs, distinct recurring providers.
                cost = self.walk.cost(h,self.work[j])*10000//120
                pool = staff[j]
                provider = pool[(i+j)%len(pool)]
                if provider==i:
                    provider = pool[(i+j+1)%len(pool)]
                offset = 3*(5*i+slot)
                t.visits[offset:offset+3] = [cost,provider,j+1]
        t.update = p.lib.village_day
        t.update.argtypes = [V,V,U,U,U,U,V,V,V,V,V]
        t.update.restype = None
        self.bind_ms = 1000*(perf_counter()-start)
        self.trips = Counter()
        self.loads = Counter()
        self.visits = [0]*6
        self.fees = [0]*6
        self.contacts = Counter()
        self.paths = [Counter(),Counter()]
        self.frontage = [Counter(),Counter()]

    def simulate(self):
        t = self.t
        start = perf_counter()
        crossing_fees = 0
        for day in range(t.days):
            away = t.accounts[3::4]
            row = t.step()
            daily = [0]*6
            for i,action in enumerate(t.actions):
                h = self.homes[i//4]
                if not (away[i]&255):
                    self.trips[h,self.job[i]] += 1
                if not action:
                    continue
                j = self.venue[i][action-1]
                v = self.work[j]
                self.trips[h,v] += 1
                price = TERMS[action-1][-1]
                daily[j] += 1
                self.visits[j] += 1
                self.fees[j] += price
                if east(h)!=east(v):
                    crossing_fees += price
                peer = t.meetings[day*N+i]
                if peer:
                    other = i//128*128+peer-1
                    self.contacts[i,other] += 1
            # One round-trip delivery per eight customers or part thereof.
            for j,count in enumerate(daily):
                if count:
                    self.loads[self.yards[j],self.work[j]] += (count+7)//8
            assert row['fees']==sum(v*price for v,price in zip(daily,(1,3,2,2,0,2)))
        elapsed = 1000*(perf_counter()-start)/t.days
        t.validate()
        assert sum(self.fees)==sum(t.accounts[::4])
        start = perf_counter()
        for k,(routes,trips) in enumerate(((self.walk,self.trips),(self.cart,self.loads))):
            for (a,b),count in trips.items():
                path = routes.path(a,b)
                for node in path[1:-1]:
                    self.frontage[k][node] += 2*count
                for u,v in zip(path,path[1:]):
                    self.paths[k][min(u,v),max(u,v)] += 2*count
        flow_ms = 1000*(perf_counter()-start)
        cross = sum(v for (i,j),v in self.contacts.items()
                    if east(self.homes[i//4])!=east(self.homes[j//4]))
        return dict(commute=sum(self.walk.cost(self.homes[i//4],j) for i,j in enumerate(self.job))/N,
                    access=sum(self.walk.cost(h,self.work[j])<=300 for h in self.homes
                               for j in range(6))*100/(6*len(self.homes)),
                    walk_min=2*sum(self.walk.cost(a,b)*v for (a,b),v in self.trips.items())/(60*N*t.days),
                    freight_min=2*sum(self.cart.cost(a,b)*v for (a,b),v in self.loads.items())/(60*t.days),
                    fees=sum(self.fees)/t.days,cross_fees=crossing_fees/t.days,
                    cross_contacts=cross/t.days,contacts=sum(self.contacts.values())/t.days,
                    repeated=sum(v>1 for v in self.contacts.values()),
                    centre_walk=self.paths[0][CENTRE]/t.days,centre_cart=self.paths[1][CENTRE]/t.days,
                    visits=sum(self.visits)/t.days,route_ms=self.walk.ms+self.cart.ms,
                    bind_ms=self.bind_ms,day_ms=elapsed,flow_ms=flow_ms)


def paired(seed,build=BUILD,days=60):
    a,b = [Village(seed,x,build,days=days) for x in (False,True)]
    rows = [a.simulate(),b.simulate()]
    diff = sum(a.venue[i][3]!=b.venue[i][3] for i in range(0,N,4))
    return a,b,rows,dict(kitchen_switch=diff,changed_contacts=len(a.contacts.keys()^b.contacts.keys()))


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    args = parser.parse_args()
    data = [paired(s)[2:] for s in args.seeds]
    for key in data[0][0][0]:
        print(key,*[round(median(rows[i][key] for rows,_ in data),3) for i in (0,1)],
              'paired',round(median(rows[1][key]-rows[0][key] for rows,_ in data),3))
    for key in data[0][1]:
        print(key,median(diff[key] for _,diff in data))
