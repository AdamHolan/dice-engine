"""E8b. Single-absence replay and live financial sensitivity."""
import argparse
import ctypes as c
from statistics import median
from time import perf_counter

from compact import Memory, Byte, U, V
from resilience import NEWS


def absences(t,local,actions):
    n = len(actions)
    if not 1<=n<=min(t.p.n,128):
        raise ValueError('expected one block')
    probe = t.p.lib.absence_probe
    probe.argtypes = [V,U,U,U,V,U,V]
    probe.restype = None
    out = (U*n)()
    probe(t.p.data,t.p.seed,t.p.day-1,n,bytes(actions),local,out)
    return [v for a,v in zip(actions,out) if a]


def run(n,seed,model,local,days,response,diagnose):
    t = Memory(n,seed,model,days,local=local)
    if not response:
        t.flags &= ~NEWS
    impacts = {False:[],True:[]}
    duration = 0
    for _ in range(days):
        start = perf_counter()
        t.step()
        duration += perf_counter()-start
        if diagnose:
            for rule in impacts:
                impacts[rule].extend(absences(t,rule,t.actions[:128]))
    t.validate()
    p = t.p
    links = p.data[9::16]
    week = t.history[(days-7)*n:(days-6)*n]
    topics = [p.data[12::16]]+[p.news[k::10] for k in range(0,10,2)]
    stats = dict(ms=1000*duration/days,
                 meetings=100*(1-bytes(t.meetings).count(0)/(n*days)),
                 retained=100*sum(a==b for a,b in zip(links,week))/n,
                 short=100*p.summary()['short_person_days']/n,
                 reach=100*sum(bool(a) for topic in topics for a in topic)/(6*n))
    for rule,samples in impacts.items():
        if samples:
            samples.sort()
            prefix = 'local_' if rule else 'linear_'
            stats[prefix+'mean']=sum(samples)/len(samples)
            stats[prefix+'p95']=samples[(95*len(samples)-1)//100]
            stats[prefix+'worst']=max(samples)
            stats[prefix+'trials']=len(samples)
    return stats,links,topics,p.data[6::16]


def compare(n,seed,model,local,days,timing):
    stats,x,a,c = run(n,seed,model,local,days,True,not timing and model=='matrix' and not local)
    if not timing:
        _,y,b,d = run(n,seed,model,local,days,False,False)
        stats.update(link_diff=100*sum(i!=j for i,j in zip(x,y))/n,
                     cash_diff=100*sum(i!=j for i,j in zip(c,d))/n,
                     news_diff=100*sum(bool(i)!=bool(j) for l,r in zip(a,b)
                                       for i,j in zip(l,r))/(6*n))
    return stats


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=5000)
    parser.add_argument('--days',type=int,default=32)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument('--timing',action='store_true')
    args = parser.parse_args()
    if not 7<=args.days<=255:
        parser.error('expected 7..255 days')
    for model in ('matrix','pack4'):
        for local in (False,True):
            rows = [compare(args.n,s,model,local,args.days,args.timing) for s in args.seeds]
            print(model,'local' if local else 'linear',
                  {k:round((max if k.endswith('worst') else sum if k.endswith('trials') else median)
                           (r[k] for r in rows),4) for k in rows[0]},flush=True)
