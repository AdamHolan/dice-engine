"""C9. Choice of supper destination after the daily activity decision."""
from collections import Counter
from functools import cache
from pathlib import Path
from random import Random
import json
import sys

import supper
import venue

@cache
def routes():
    record=supper.f.load()[0]
    case=json.loads((venue.ROOT/'supper_links.json').read_text())[0]
    world=supper.terrain.woods(supper.terrain.subsistence.SURVEYS[0])
    times,_=supper.network(world,record['runs'][0])
    extra=case['shared']['site']
    homes=dict(supper.f.membership(record))
    trips=[]
    for i in range(venue.SIZE):
        h=homes[i]
        pair=times[h][world['common']],times[h][extra]
        if min(pair)!=case['shared']['seconds'][str(h)]:
            raise ValueError('supper routes changed')
        trips.append(pair)
    return trips

class Supper:
    def __init__(self,n,budget,placebo=False):
        self.trips=[routes()[i%venue.SIZE] for i in range(n)]
        self.best=[-1]*n
        self.last=[0]*n
        self.previous=[-1]*n
        self.budget=budget
        self.placebo=placebo
        self.stats=Counter(gained=0,lost=0,detours=0,extra_seconds=0,signals=0,shared=0,eligible=0,
                           unmatched=0,visits=0,walk=0,paired_best=0,secondary=0)
        self.contacts=[set() for _ in range(n)]
        self.days=[0]*n
        self.paired=[0]*n

    def choose(self,day,towns,labels):
        # Hypothesis: yesterday's supper site is shared with an active
        # contact. No access to today's peers or future attendance.
        self.nearest=labels.copy()
        signals={}
        for i,j in enumerate(self.best):
            if labels[i] not in (1,2):
                continue
            t=self.trips[i]
            if t[labels[i]-1]!=min(t):
                raise ValueError('expected nearest site')
            if j>=0 and towns[i]==towns[j]==self.previous[j] and self.last[j] in (1,2):
                signals.setdefault(towns[i],[]).append((i,self.last[j]))
        for town,pairs in signals.items():
            sites=[site for _,site in pairs]
            if self.placebo=='matched':
                # Preserve the cue counts within each identical route pair.
                # This holds detour counts fixed for this day's incoming state.
                buckets={}
                for k,(i,_) in enumerate(pairs):
                    buckets.setdefault(self.trips[i],[]).append(k)
                rng=Random(900000+day*100+town)
                for indices in buckets.values():
                    donors=indices.copy()
                    rng.shuffle(donors)
                    values=[sites[k] for k in donors]
                    for k,v in zip(indices,values):
                        sites[k]=v
            elif self.placebo:
                Random(900000+day*100+town).shuffle(sites)
            for (i,_),site in zip(pairs,sites):
                self.stats['signals']+=1
                t=self.trips[i]
                extra=t[site-1]-min(t)
                if 0<extra<=self.budget:
                    labels[i]=site
                    self.stats['detours']+=1
                    self.stats['extra_seconds']+=extra

    def observe(self,day,towns,labels,peers):
        s=self.stats
        for i,site in enumerate(labels):
            if site not in (1,2):
                continue
            self.days[i]+=1
            s['visits']+=1
            s['walk']+=self.trips[i][site-1]
            s['secondary']+=site==2
            j=self.best[i]
            if j>=0 and towns[i]==towns[j]:
                if site!=self.nearest[i]:
                    s['gained']+=labels[j]==site
                    s['lost']+=labels[j]==self.nearest[i]
                s['eligible']+=1
                s['shared']+=labels[j]==site
                s['paired_best']+=peers[i]==j
            if peers[i]<0:
                s['unmatched']+=1
            else:
                self.contacts[i].add(peers[i])
                self.paired[i]+=1
        self.previous=towns.copy()
        self.last=labels.copy()

    def summary(self):
        return dict(self.stats,distinct=sum(map(len,self.contacts)),
                    isolated=sum(d>0 and not p for d,p in zip(self.days,self.paired)),
                    low_access=sum(d>=10 and 2*p<d for d,p in zip(self.days,self.paired)))

def experiment(build):
    out=[]
    for seed in (70000,71000,72000):
        for budget,placebo in ((0,False),(30,False),(60,False),(60,True),(150,False),(150,True),(60,'matched'),(150,'matched')):
            model=Supper(1020,budget,placebo)
            row,reports,links=venue.run(build,attendance=model,seed=seed)
            if not budget:
                base=reports
                digest=row['digest']
                if seed==70000:
                    assert digest==json.loads((venue.ROOT/'venue.json').read_text())['stable']['digest']
            if budget==30:
                assert digest==row['digest']
            result=dict(seed=seed,budget=budget,placebo=placebo,**model.summary(),
                        reach=row['reached'],changed=sum(x!=y for x,y in zip(base,reports)),
                        digest=row['digest'])
            out.append(result)
            print(seed,budget,placebo,*[result[k] for k in ('detours','shared','paired_best','distinct','unmatched','changed')],flush=True)
    (venue.ROOT/'attendance.json').write_text(json.dumps(out,indent=2)+'\n')

if __name__=='__main__':
    experiment(Path(sys.argv[1]))
