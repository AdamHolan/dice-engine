"""E7c. Fit local contacts, evaluate future activity, replay a matched E5 news probe."""
import argparse
import ctypes as c
from statistics import median
from time import perf_counter

from integrated import BUILD, Integrated, U, V, TOPICS
from resilience import Economy
from preferences import BASE

MODES = ('fixed','recent','remember','familiar','shuffle')
FIT_DAYS, TEST_DAYS = 32,14


def history(n,seed,held,build=BUILD,wide=0):
    t = Economy(n,seed,'security',held,build,wide)
    trace = (c.c_uint8*(n*(FIT_DAYS+TEST_DAYS)))()
    capture = t.p.lib.capture_actions
    capture.argtypes = [V,U,V]
    capture.restype = None
    for day in range(FIT_DAYS+TEST_DAYS):
        t.step()
        capture(t.t.state,n,c.byref(trace,n*day))
    t.validate()
    return t.p,trace


def links(p,trace,mode):
    if not isinstance(trace,c.c_uint8*(p.n*(FIT_DAYS+TEST_DAYS))):
        raise ValueError('invalid activity trace')
    fn = p.lib.encounter_links
    fn.argtypes = [V,U,U,V,U,V]
    fn.restype = None
    out = (U*(3*p.n))()
    fn(p.data,p.n,p.seed,trace,MODES.index(mode),out)
    return out


def probe(n,seed,peers,build=BUILD,wide=0):
    # Counterfactual replay from identical initial exposures. No later
    # knowledge is imported from the training population.
    p = Integrated(n,seed,'reserve',1,build,wide).p
    p.data[9::p.size//4] = peers
    p.advance(32)
    p.validate()
    return p


def compare(n,seed,held):
    p,trace = history(n,seed,held)
    wages = p.data[2::16]
    low = []
    for i in range(0,n,4):
        group = wages[i:i+4]
        low.extend([sum(group)<11*len(group)]*len(group))
    future = [trace[i*n:(i+1)*n] for i in range(FIT_DAYS,FIT_DAYS+TEST_DAYS)]
    # A held-out profile is descriptive only. Exclude tied and idle residents.
    profiles = []
    for choices in zip(*future):
        counts = [choices.count(j) for j in range(1,6)]
        most = max(counts)
        profiles.append(counts.index(most)+1 if counts.count(most)==1 else 0)
    result = {}
    for mode in MODES:
        start = perf_counter()
        out = links(p,trace,mode)
        fit_ms = 1000*(perf_counter()-start)
        peers = out[::3]
        same = sum(a and a==day[j] for day in future for a,j in zip(day,peers))
        cross = sum(low[i]!=low[j] for i,j in enumerate(peers))
        q = probe(n,seed,peers)
        heard = [q.data[12::16]]+[q.news[k::10] for k in range(0,10,2)]
        if mode=='fixed':
            baseline = heard
        if mode=='recent':
            recent = heard
        versus_recent = 0
        if mode in ('remember','familiar','shuffle'):
            versus_recent = sum(bool(a)!=bool(b) for x,y in zip(heard,recent) for a,b in zip(x,y))
        changed = sum(bool(a)!=bool(b) for x,y in zip(heard,baseline) for a,b in zip(x,y))
        total = sum(bool(a) for topic in heard for a in topic)
        poorer = sum(bool(a) and l for topic in heard for a,l in zip(topic,low))
        count = sum(low)
        classified = [(profiles[i],profiles[j]) for i,j in enumerate(peers)
                      if profiles[i] and profiles[j]]
        overlap = sum(a==b for a,b in classified)
        audiences = {}
        for k,name in enumerate(BASE,1):
            group = [i for i,v in enumerate(profiles) if v==k]
            if group:
                audiences[name] = 100*sum(bool(topic[i]) for topic in heard for i in group)/(len(group)*len(TOPICS))
        result[mode] = dict(**audiences,profile_match=100*overlap/max(1,len(classified)),
                            classified=100*len(classified)/n,
                            repeat=100*sum(v>=2 for v in out[1::3])/n
                            if mode not in ('fixed','recent') else None,
                            mutual=100*sum(peers[j]==i for i,j in enumerate(peers))/n,
                            unchosen=100*(n-len(set(peers)))/n,
                            vs_recent=100*versus_recent/(n*len(TOPICS))
                            if mode not in ('fixed','recent') else None,
                            alignment=100*same/(n*TEST_DAYS),cross=100*cross/n,
                            reach=100*total/(n*len(TOPICS)),changed=100*changed/(n*len(TOPICS)),
                            low=100*poorer/(max(1,count)*len(TOPICS)),
                            high=100*(total-poorer)/(max(1,n-count)*len(TOPICS)),
                            fit_ms=fit_ms)
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=10000)
    parser.add_argument('--held',type=int,choices=(1,3),default=1)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    args = parser.parse_args()
    runs = [compare(args.n,seed,args.held) for seed in args.seeds]
    for mode in MODES:
        print(mode,{k:round(median(r[mode][k] for r in runs),4) for k in runs[0][mode] if all(r[mode].get(k) is not None for r in runs)},flush=True)
