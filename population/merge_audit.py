"""Disposable C8 integration audit. No writes to source archives or campaigns."""
import ctypes as c
import hashlib
import json
from pathlib import Path
import resource
import subprocess
import sys
from statistics import median
from time import perf_counter

import founding_day as f
from compact import Memory

ROOT=Path(__file__).resolve().parent
SIZES=(1000,10000,100000,300000,1000000)
DAYS=30
SEED=7


def pattern():
    record=f.load()[0]
    case=json.loads((ROOT/'supper_links.json').read_text())[0]
    if case['source']!=record['id'] or case['order']!=record['runs'][0]['order']:
        raise ValueError('C6/C3 layout mismatch')
    shared=case['shared']
    homes=dict(f.membership(record))
    trips={}
    for home in record['runs'][0]['history']:
        h=home['id']
        trips[h]=[(2*home['routes'][k]['effort']+124)//125 for k in f.DEST]
        trips[h][3]=shared['seconds'][str(h)]
    return homes,trips,shared['users']


def setup(n,days,build,wide=0,packed=False):
    homes,trips,users=pattern()
    size=len(homes)
    t=Memory(n,SEED,'pack4',days,build=build,wide=wide)
    # Scale fixture: start the template afresh in each 128-resident
    # catchment. Repeat home costs to fill its remaining 43 positions.
    # The packed negative control lays 85-person villages end to end.
    span=size if packed else 128
    t.bind_households((i,((i//span)*2+(i%span)//size)*len(trips)+homes[i%span%size])
                      for i in range(n))
    t.visits=(f.U*(15*n))()
    providers=f.Random(SEED)
    for i in range(n):
        h=homes[i%span%size]
        labels=(3,4,5,2 if h in users else 1,0)
        for j,seconds in enumerate(trips[h]):
            # Seeded service fees retain the C4 population-wide pool.
            t.visits[15*i+3*j:15*i+3*j+3]=seconds*10000//240,(i+providers.randrange(1,n))%n,labels[j]
    t.update=t.p.lib.village_day
    t.update.argtypes=[f.V,f.V,f.U,f.U,f.U,f.U,f.V,f.V,f.V,f.V,f.V]
    t.update.restype=None
    return t


def buffers(t):
    p=t.p
    live=sum(c.sizeof(a) for a in (p.data,p.news,p.groups,t.t.state,t.accounts,t.data,t.visits,t.members) if a is not None)
    scratch=sum(c.sizeof(a) for a in (p.sources,t.cohort,t.actions))
    history=c.sizeof(t.history)+c.sizeof(t.meetings)
    return dict(live=live,scratch=scratch,history=history,menu=len(t.t.menu))


def timed(fn,elapsed,key):
    def call(*args):
        start=perf_counter()
        result=fn(*args)
        elapsed[key]=(perf_counter()-start)*1000
        return result
    return call


def run(n,days,build,wide=0,legacy=False):
    start=perf_counter()
    t=Memory(n,SEED,"pack4",days,build=build,wide=wide) if legacy else setup(n,days,build,wide)
    setup_s=perf_counter()-start
    elapsed={}
    for name in ('account_day' if legacy else 'household_day','social','account_projects'):
        setattr(t.p.lib,name,timed(getattr(t.p.lib,name),elapsed,name))
    t.update=timed(t.update,elapsed,'encounters')
    rows=[]
    for day in range(1,days+1):
        start=perf_counter()
        result=t.step()
        rows.append(dict(day=day,ms=1000*(perf_counter()-start),**elapsed,
                         starts=result['start'],fees=result['fees']))
    start=perf_counter()
    t.validate()
    validation_s=perf_counter()-start
    digest=hashlib.sha256()
    for a in (t.p.data,t.p.news,t.accounts,t.t.state,t.data,t.history,t.meetings):
        digest.update(a)
    peak=resource.getrusage(resource.RUSAGE_SELF).ru_maxrss*1024
    return dict(n=n,days=days,seed=SEED,setup_s=setup_s,validation_s=validation_s,
                peak=peak,buffers=buffers(t),digest=digest.hexdigest(),
                mean_ms=sum(r['ms'] for r in rows)/days,median_ms=median(r['ms'] for r in rows),rows=rows)


if __name__=='__main__':
    if len(sys.argv)>2:
        print(json.dumps(run(int(sys.argv[2]),DAYS,Path(sys.argv[1]),legacy=len(sys.argv)>3)))
    else:
        build=Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD
        results=[]
        for n in SIZES:
            row=json.loads(subprocess.check_output([sys.executable,__file__,str(build),str(n)]))
            print(n,row['setup_s'],row['mean_ms'],row['peak'],flush=True)
            results.append(row)
        base=subprocess.check_output([sys.executable,__file__,str(build),str(SIZES[-1]),'legacy'])
        (ROOT/'merge_legacy.json').write_bytes(base)
        (ROOT/'merge_scale.json').write_text(json.dumps(results,separators=(',',':')))
