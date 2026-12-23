"""E8c. One-rule removals in the E8b pilot. Rates are per 100 unless noted."""
import argparse
import json
from statistics import median
from time import perf_counter

from compact import Memory, BUILD
from feedback import Feedback
from pilot import DECAY, RELEVANCE, BULLETINS, ORIGINS, INTERESTS
from resilience import EXACT, RECYCLE, TIME, SECURITY, NEWS

DROP = dict(expenses=EXACT,circulation=RECYCLE,shifts=TIME,stress=SECURITY,warnings=NEWS)
ADD = dict(temperament=64,inertia=128,forecast=256,satisfaction=512,
           anticipation=1024,deferral=2048)
SOCIAL = dict(decay=DECAY,relevance=RELEVANCE)
COMMUNITY = dict(notices=BULLETINS,origins=ORIGINS,affinity=INTERESTS)
FREE = dict(overhead=(12,),stamina=(14,),focus=(15,),effort=(14,15))
CASES = ['baseline',*ADD,*FREE,*DROP,'pooling',*SOCIAL,*COMMUNITY,'attention','familiarity']


def trial(n,seed,days,case,build=BUILD):
    if case not in CASES:
        raise ValueError('unknown comparison')
    if case=='familiarity':
        return Feedback(n,seed,'recent',days=days,build=build)
    t = Memory(n,seed,'pack4',days,build=build)
    p = t.p
    t.flags = (t.flags & ~DROP.get(case,0)) | ADD.get(case,0)
    p.pooled = case!='pooling'
    p.rules &= ~SOCIAL.get(case,0)
    if case in COMMUNITY:
        p.community &= ~COMMUNITY[case]
        p.prepare_groups()
    if case=='attention':
        p.mode = 1  # parallel communication
    if case in FREE:
        menu = bytearray(t.t.menu)
        for j in range(5):
            for offset in FREE[case]:
                menu[j*20+offset] = 0
        t.t.menu = bytes(menu)
    return t


def run(n,seed,days,case,build=BUILD):
    t = trial(n,seed,days,case,build)
    p = t.p
    start = perf_counter()
    rows = [t.step() for _ in range(days)]
    ms = 1000*(perf_counter()-start)/days
    t.validate()
    total = {k:sum(d[k] for d in rows) for k in rows[0]}
    assert total['start']==total['finish']+total['forced']+total['quit']+rows[-1]['active']
    wages,misses = p.data[2::16],p.data[7::16]
    people,short = [0,0],[0,0]
    for i in range(0,n,4):
        group = wages[i:i+4]
        k = int(sum(group)>=11*len(group))
        people[k] += len(group)
        short[k] += sum(misses[i:i+4])
    topics = [p.data[12::16]]+[p.news[j::10] for j in range(0,10,2)]
    heard = bytes(bool(v) for topic in topics for v in topic)
    retention = sum(a==b for a,b in zip(p.data[9::16],t.history[(days-7)*n:(days-6)*n]))
    return dict(ms=ms,finish=100*total['finish']/(n*days),switch=100*total['switch']/(n*days),
                forced=100*total['forced']/(n*days),gap=total['gap']/(n*days),
                low=100*short[0]/max(1,people[0]),high=100*short[1]/max(1,people[1]),
                week=100*retention/n,reach=100*sum(heard)/len(heard)),heard


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=5000)
    parser.add_argument('--days',type=int,default=180)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument("--cases",nargs="+",choices=CASES[1:])
    args = parser.parse_args()
    if not 7<=args.days<=255:
        parser.error('expected 7..255 days')
    ref = {}
    for case in ['baseline',*(args.cases or CASES[1:])]:
        rows = []
        for s in args.seeds:
            row,heard = run(args.n,s,args.days,case)
            if case=='baseline':
                ref[s] = heard
            row['changed'] = 100*sum(a!=b for a,b in zip(heard,ref[s]))/len(heard)
            rows.append(row)
        print(json.dumps(dict(removed=case,**{k:round(median(r[k] for r in rows),4)
                                              for k in rows[0]})),flush=True)
