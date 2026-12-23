"""C2b.4. Fixed founding point, pre-construction land and access diagnostics."""
from collections import deque
import json
from math import hypot
import struct
import subprocess
import sys
from founding import ROOT, W, N, IDS, inputs, coords

RADII=(8,32,48)
POP=(12000,168000,120000)
R=RADII[-1]
LANDING=197*W+239


def point(pair):
    return round(pair[1]*8)*W+round(pair[0]*8)


def delta(a,b):
    return a%W-b%W,a//W-b//W


def bridge(a,b):
    x,y=delta(a,b)
    if abs(x)+abs(y)==2 and x*y==0:
        return ((a+b)//2,1 if x else 2)


def trace(parent,target):
    if parent[target]<0:
        return []
    route=[target]
    while parent[route[-1]]!=route[-1]:
        route.append(parent[route[-1]])
    return route[::-1]


def spans(route):
    return [bridge(a,b) for a,b in zip(route,route[1:]) if bridge(a,b)]


class Survey:
    def __init__(self,binary):
        self.binary=binary
        self.source=json.loads((ROOT/'founders.json').read_text())
        seed=self.source['seed']
        if IDS[seed]!=self.source['terrain']:
            raise ValueError('wrong terrain')
        self.key,self.raw,self.env=inputs(seed)
        self.water=self.raw[16::20]
        self.oak=point(self.source['oak'])
        self.rings=[[],[],[]]
        self.good=set()
        for y in range(-R,R+1):
            for x in range(-R,R+1):
                d=x*x+y*y
                if d>R*R:
                    continue
                i=self.oak+y*W+x
                self.rings[sum(d>r*r for r in RADII)].append(i)
                if not self.water[i] and self.raw[i*20+19]<=25 and self.env[i*12+10]<50:
                    self.good.add(i)
        self.cells=set(sum(self.rings,[]))
        self.docks=self.banks()

    def banks(self):
        # Trace only across Sweetwater. Count edge contact, not diagonal contact.
        if self.water[LANDING]!=4:
            raise ValueError('expected the previous ferry point on Sweetwater')
        queue=deque([LANDING])
        dist={LANDING:0}
        docks={}
        while queue:
            i=queue.popleft()
            for j in (i-W,i+W,i-1,i+1):
                if j not in self.cells:
                    continue
                if self.water[j]==4 and j not in dist:
                    dist[j]=dist[i]+125
                    queue.append(j)
                elif not self.water[j]:
                    docks[j]=min(docks.get(j,99999),dist[i]+125)
        return docks

    def walk(self,policy,wet=False,strict=False,radius=R):
        mask=bytearray(N)
        if not isinstance(policy,int):
            for i,bit in policy:
                mask[i]|=bit
            policy=-1
        header=struct.pack('=5i',self.oak,radius,strict,wet,policy)
        output=subprocess.check_output([self.binary],input=header+self.raw+self.env+mask)
        result=memoryview(output).cast('i')
        if len(result)!=2*N:
            raise ValueError('invalid walk raster')
        return result[:N],result[N:]

    def assess(self,policy,wet=False,strict=False,radius=R,dock=None):
        costs,parent=self.walk(policy,wet,strict,radius)
        reached={i for i in self.cells if parent[i]>=0}
        good=self.good & reached
        counts=[sum(i in good for i in ring) for ring in self.rings]
        # Prefer the nearest available bank to the historic water sample.
        choices=sorted((self.docks[j],costs[j],j) for j in reached & self.docks.keys())
        site=dock if dock is not None else (choices[0][2] if choices else None)
        path=trace(parent,site) if site is not None else []
        length=sum(hypot(*delta(a,b))*125 for a,b in zip(path,path[1:]))
        return dict(counts=counts,connected=len(good),site=site,
                    offset=self.docks.get(site),cost=costs[site] if path else None,
                    length=round(length),path=path,bridges=spans(path),
                    reached=sorted(reached))

    def expand(self,chosen,radius,strict=True):
        # Only try links from reachable to disconnected dry land. Greedy gain
        # in suitable cells, breaking ties by safer banks and walking effort.
        base=self.assess(chosen,radius=radius,strict=strict)
        seen=set(base['reached'])
        options=[]
        for i in sorted(seen):
            for d in (1,-1,W,-W):
                j=i+2*d
                if (j not in self.cells or j in seen or self.water[j] or (strict and j not in self.good) or
                    self.water[i+d] not in (1,2) or hypot(*delta(j,self.oak))>radius):
                    continue
                link=bridge(i,j)
                hazard=max(self.env[k*12+10] for k in (i,j))
                options.append((link,hazard))
        best=None
        for link,hazard in options:
            costs,parent=self.walk(chosen+[link],radius=radius,strict=strict)
            gain=sum(parent[i]>=0 for i in self.good)-base['connected']
            if gain<=0:
                continue
            mid,bit=link
            d=1 if bit==1 else W
            item=(-gain,hazard,max(costs[mid+d],costs[mid-d]),link)
            if best is None or item<best:
                best=item
        return best


def report(s):
    dock=s.assess(0)['site']
    if dock is None:
        raise ValueError('no dry approach to a ferry bank')
    route=s.assess(1,dock=dock)
    links=route['bridges'][:]
    # Test one middle-ring expansion, then up to three outer additions.
    for r in (32,48,48,48):
        best=s.expand(links,r)
        if best:
            links.append(best[-1])
    # Optional historical shortcut before growth reaches the outer crossing.
    shortcut=s.expand(links,32,strict=False)
    if shortcut:
        links.append(shortcut[-1])
    results=[]
    for policy in [links[:n] for n in range(len(links)+1)]+[2]:
        a=s.assess(policy,dock=dock)
        wet=s.assess(policy,wet=True,dock=dock)
        a['wetCost']=wet['cost']
        a['wetLength']=wet['length']
        a['wetPath']=wet['path']
        strict=s.assess(policy,strict=True)
        a['strict']=strict['connected']
        a['safe']=strict['reached']
        a['stages']=[s.assess(policy,radius=r)['counts'][k] for k,r in enumerate(RADII)]
        a['riskSamples']=sum(s.env[j*12+10]>=50 for j in a['path'])
        results.append(a)
        print("ceiling" if policy==2 else len(policy),a['connected'],a['counts'],a['stages'],
              a['strict'],a['length'],a['cost'],a['wetCost'],a['riskSamples'])
    print('links',[(coords(i),s.water[i]) for i,_ in links])
    print('dock',coords(dock),'wet exposure',s.env[dock*12+10])
    cells=sorted(s.cells)
    return dict(parent=s.key,oak=s.oak,landing=LANDING,bank=dock,
                docks=sorted(s.docks),links=links,results=results,
                population=POP,good=sorted(s.good),cells=cells,
                counts=[len(s.good.intersection(r)) for r in s.rings],
                water=[s.water[i] for i in cells],flood=[s.env[i*12+10] for i in cells],
                homes=list(map(point,s.source['ordinary']['homes'])),
                fields=list(map(point,s.source['ordinary']['fields'])))


if __name__=='__main__':
    payload=report(Survey(sys.argv[1]))
    data=json.dumps(payload,separators=(',',':'))
    template=(ROOT/'viability_template.html').read_text()
    (ROOT/'viability.html').write_text(template.replace('__DATA__',data))
    (ROOT/'viability.json').write_text(data)
