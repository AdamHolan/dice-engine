"""C4. Bind C3 reservations to the existing E7b daily choice and cash loop."""
import ctypes as c
import hashlib
import json
from pathlib import Path
from random import Random
from statistics import mean
import sys

from resilience import BUILD, Economy, U, V
from preferences import BASE

ROOT = Path(__file__).resolve().parent
ARCHIVE = ROOT.parent/'landscape'/'settlement.json'
DAYS = 60
SEEDS = range(12)
# Archive, expedition departure, lecture, communal supper, garden.
DEST = (0,1,0,0,2)


def load():
    records = json.loads(ARCHIVE.read_text())
    for record in records:
        body = {k:v for k,v in record.items() if k!='id'}
        if hashlib.sha256(json.dumps(body,separators=(',',':')).encode()).hexdigest()!=record['id']:
            raise ValueError('C3 trial digest mismatch')
    return records


def membership(record):
    return [(i,h['id']) for h in record['roster'] for i in range(h['start'],h['end'])]


def bind(record, run, seed, build, wide, pairs, neutral, supper=None):
    n = sum(record['profile']['sizes'])
    t = Economy(n,seed,'late',build=build,wide=wide)
    t.bind_households(pairs)
    p = t.p
    homes = p.data[::p.size//4]
    sites = {event['id']:event for event in run['history']}
    if len(sites)!=len(run['history']) or set(homes)!=set(sites):
        raise ValueError('missing or duplicate household')
    trips = {}
    for h,event in sites.items():
        routes = event['routes']
        if event['site']<0 or len(routes)!=3 or any(
                a['path'][0]!=event['door'] or a['path'][-1]!=target or a['to']!=target
                for a,target in zip(routes,event['targets'],strict=True)):
            raise ValueError('invalid home access')
        # Effort is friction-adjusted cm. Walk at 1.25 m/s, return same way.
        trips[h] = [(2*routes[k]['effort']+124)//125 for k in DEST]
    if supper is not None:
        if set(supper)!=set(trips) or any(type(v)!=int or not 0<=v<=86400 for v in supper.values()):
            raise ValueError('invalid supper travel times')
        for h,seconds in supper.items():
            trips[h][3] = seconds
    t.visits = (U*(15*n))()
    providers = Random(seed)
    for i,h in enumerate(homes):
        for j,seconds in enumerate(trips[h]):
            # C1 scale. Hold fee recipients fixed between matched layouts.
            cost = 0 if neutral else seconds*10000//240
            off = 3*(5*i+j)
            t.visits[off:off+3] = cost,(i+providers.randrange(1,n))%n,j+1
    p.lib.capture_actions.argtypes = [V,U,V]
    p.lib.capture_actions.restype = None
    return t,homes,trips


def simulate(record, run, seed, build=BUILD, wide=0, pairs=None, neutral=False, supper=None, *, days_out=None):
    t,homes,trips = bind(record,run,seed,build,wide,
                         membership(record) if pairs is None else pairs,neutral,supper)
    p = t.p
    actions = (c.c_uint8*p.n)()
    counts = {h:[0]*5 for h in trips}
    trace = hashlib.sha256()
    for _ in range(DAYS):
        t.step()
        p.lib.capture_actions(t.t.state,p.n,actions)
        trace.update(bytes(actions))
        if days_out is not None:
            days_out.append(bytes(actions))
        for h,a in zip(homes,actions):
            if a:
                counts[h][a-1] += 1
    t.validate()
    seconds = {h:sum(a*b for a,b in zip(trips[h],v)) for h,v in counts.items()}
    return dict(trace=trace.hexdigest(),visits=[sum(v) for v in zip(*counts.values())],
                households={h:dict(seconds=seconds[h],visits=counts[h]) for h in counts},
                walk=sum(seconds.values()),fees=t.fees,shifts=t.assigned,
                short=sum(p.data[7::p.size//4]))


def experiment(build):
    results = []
    for record in load():
        n = len(membership(record))
        rows = []
        for seed in SEEDS:
            pair = [simulate(record,run,seed,build) for run in record['runs']]
            rows.append(pair)
        summary = []
        for group in zip(*rows):
            summary.append(dict(minutes=round(mean(r['walk'] for r in group)/(60*n*DAYS),3),
                visits=dict(zip(BASE,[round(mean(v),2) for v in zip(*(r['visits'] for r in group))])),
                short=round(mean(r['short'] for r in group),2)))
        print(record['name'],record['detail'],summary,flush=True)
        results.append(dict(source=record['id'],detail=record['detail'],residents=n,
                            summary=summary,pairs=rows))
    return dict(days=DAYS,seeds=list(SEEDS),activities=list(BASE),results=results)


if __name__=='__main__':
    report=experiment(Path(sys.argv[1]) if len(sys.argv)>1 else BUILD)
    (ROOT/'founding_day.json').write_text(json.dumps(report,separators=(',',':')))
    sizes=[r['profile']['sizes'] for r in load()]
    html=(ROOT/'founding_day_template.html').read_text()
    (ROOT/'founding_day.html').write_text(html.replace('__REPORT__',json.dumps(report)).replace('__SIZES__',json.dumps(sizes)))
