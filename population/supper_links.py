"""C6. Matched supper contacts on frozen C5 attendance, then fresh rumour probes."""
from collections import Counter
import ctypes as c
import hashlib
import json
import sys
from statistics import mean

import supper as s
from pilot import Journal
from compact import WIDTH

f = s.f
U,V = f.U,f.V
Byte = c.c_uint8


def locations(world,run,sizes):
    times,sites = s.network(world,run)
    common = world['common']
    def users(site):
        return sorted(h for h,t in times.items() if t[site]<t[common])
    eligible = [i for i in sites if len(users(i))>=2]
    if not eligible:
        raise ValueError('no shared site')
    for name,options in [('fast',sites),('shared',eligible)]:
        site = s.choose(times,common,options,sizes)
        yield name,dict(site=site,users=users(site),
                        seconds={h:min(t[common],t[site]) for h,t in times.items()})


class Contacts:
    """One native familiarity table on a copy of initial residents."""
    def __init__(self,p,homes,users,split,other=False,memory="pack4"):
        if p.n>128:
            raise ValueError('requires one encounter block')
        self.data = type(p.data).from_buffer_copy(p.data)
        self.labels = (U*(15*p.n))()
        self.mode=list(WIDTH).index(memory)
        self.memory = (Byte*(WIDTH[memory]*p.n))()
        self.counts = Counter()
        for i,h in enumerate(homes):
            # Three shared activities bridge the supper groups. Gardens
            # are household-specific in the forest, so omit them throughout.
            if other:
                for j in range(3):
                    self.labels[15*i+3*j+2]=3+j
            self.labels[15*i+11] = 2 if split and h in users else 1
        self.update=p.lib.village_day
        self.update.argtypes=[V,V,U,U,U,U,V,V,V,V,V]
        self.update.restype=None

    def step(self,t):
        p=t.p
        actions,met,old=(Byte*p.n)(),(Byte*p.n)(),(U*p.n)()
        self.update(self.data,t.t.state,p.n,p.seed,p.day,self.mode|16,actions,met,
                    self.memory,old,self.labels)
        for i,peer in enumerate(met):
            if peer:
                j=peer-1
                if (not actions[i] or actions[i]!=actions[j] or
                    not self.labels[15*i+3*actions[i]-1] or
                    self.labels[15*i+3*actions[i]-1]!=self.labels[15*j+3*actions[j]-1]):
                    raise ValueError('encounter outside shared activity')
                self.counts[i,j]+=1
        self.last_meetings = bytes(met)
        return bytes(actions)


def probe(p,data,homes,users):
    # One independent trial per origin. Clear payroll reports. Start a single
    # house rumour on day 7, with no other origins or institutional publication.
    stride=p.size//4
    for i in range(p.n):
        data[stride*i+12]=data[stride*i+13]=0
    reach=cross=0
    matrix=Counter()
    for origin in range(p.n):
        news=(U*(p.n*10))()
        news[origin*10+8:origin*10+10]=7,origin+1
        for day in range(8,18):
            p.lib.social(data,p.n,day,p.seed,p.rules,Journal(),news,p.mode,
                         p.groups,p.community & 2,None)
        for i,day in enumerate(news[8::10]):
            if day and i!=origin:
                reach+=1
                cross+=((homes[i] in users)!=(homes[origin] in users))
                matrix[homes[origin],homes[i]]+=1
    return reach,cross,grid(matrix,homes)


def grid(counts,homes):
    labels=sorted(set(homes))
    return [[counts[i,j] for j in labels] for i in labels]


def metrics(p,model,homes,users):
    counts=model.counts
    stride=p.size//4
    ties=Counter()
    for i,j in enumerate(model.data[9::stride]):
        if counts[i,j]:
            ties[homes[i],homes[j]]+=1
        elif any(a==i for a,b in counts):
            raise ValueError('missing learned contact')
    reach,cross,matrix=probe(p,model.data,homes,users)
    return dict(encounters=sum(counts.values()),repeats=sum(v-1 for v in counts.values()),
                learned=sum(ties.values()),links=grid(ties,homes),reach=reach,cross=cross,news=matrix)


def simulate(rec,run,seed,case,build,wide=0):
    t,homes,trips=f.bind(rec,run,seed,build,wide,f.membership(rec),False,case['seconds'])
    users=case['users']
    models={name:Contacts(t.p,homes,users,split,other)
            for name,split,other in [('pooled',False,False),('split',True,False),
                                     ('mixedPool',False,True),('mixedSplit',True,True)]}
    trace=hashlib.sha256()
    overlap=walk=visits=0
    for _ in range(f.DAYS):
        t.step()
        actions=models['pooled'].step(t)
        if any(m.step(t)!=actions for name,m in models.items() if name!='pooled'):
            raise ValueError('unmatched choices')
        trace.update(actions)
        diners=[h for h,a in zip(homes,actions) if a==4]
        overlap+=len(set(diners).intersection(users))>=2
        visits+=len(diners)
        walk+=sum(trips[h][3] for h in diners)
    t.validate()
    measures={name:metrics(t.p,m,homes,users) for name,m in models.items()}
    return dict(seed=seed,visits=visits,walk=walk,days=overlap,trace=trace.hexdigest(),
                **measures)


def experiment(build):
    out=[]
    prior=json.loads((f.ROOT/'supper.json').read_text())
    for rec,src in zip(f.load(),[*s.terrain.subsistence.SURVEYS,None],strict=True):
        world=s.terrain.woods(src) if src else s.terrain.generic()
        sizes={h['id']:h['end']-h['start'] for h in rec['roster']}
        for run in rec['runs']:
            baseline=prior[len(out)]
            if (baseline['source'],baseline['order'])!=(rec['id'],run['order']):
                raise ValueError('C5 source mismatch')
            row=dict(source=rec['id'],detail=rec['detail'],order=run['order'],sizes=sizes)
            for name,case in locations(world,run,sizes):
                rows=[simulate(rec,run,k,case,build) for k in s.TEST]
                if name=='fast':
                    saved=baseline['cases']['population']
                    if case['site']!=saved['site'] or any(
                            (a['seed'],a['trace'],a['walk'])!=(b['seed'],b['trace'],b['supper'])
                            for a,b in zip(rows,saved['rows'],strict=True)):
                        raise ValueError('C5 baseline mismatch')
                row[name]=dict(case,rows=rows)
                print(rec['detail'],run['order'],name,case['users'],
                      round(mean(a['days'] for a in rows),1),round(mean(a['walk'] for a in rows)/3600,1),
                      *[[round(mean(a[m][k] for a in rows),1) for k in ('repeats','reach','cross')]
                        for m in ('pooled','split')])
            out.append(row)
    return out


if __name__=='__main__':
    report=experiment(f.Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD)
    text=json.dumps(report,separators=(',',':'))
    (f.ROOT/'supper_links.json').write_text(text)
    template=(f.ROOT/'supper_links_template.html').read_text()
    (f.ROOT/'supper_links.html').write_text(template.replace('__REPORT__',text))
