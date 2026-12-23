"""C5. One extra serving point on the union of saved walking paths."""
from collections import defaultdict
from heapq import heappush, heappop
import json
from statistics import mean
import sys

import founding_day as f

sys.path.insert(0,str(f.ARCHIVE.parent))
import settlement as terrain

TRAIN = range(6)
TEST = range(6,12)


def distances(graph,start):
    costs = {start:0}
    queue = [(0,start)]
    while queue:
        cost,i = heappop(queue)
        if cost!=costs[i]:
            continue
        for j,weight in graph[i].items():
            if j not in costs or cost+weight<costs[j]:
                costs[j] = cost+weight
                heappush(queue,(cost+weight,j))
    return costs


def network(world,run):
    graph = defaultdict(dict)
    w,step,friction = world['w'],world['metres'],world['friction']
    for home in run['history']:
        for route in home['routes']:
            path = route['path']
            for i,j in zip(path,path[1:]):
                diagonal = i%w!=j%w and i//w!=j//w
                cm = step*(141 if diagonal else 100)
                graph[i][j] = graph[j][i] = cm*(200+friction[i]+friction[j])//200
    times = {}
    for home in run['history']:
        costs = distances(graph,home['door'])
        if len(costs)!=len(graph) or any(costs[r['to']]!=r['effort'] for r in home['routes']):
            raise ValueError('inconsistent source walks')
        times[home['id']] = {i:(2*d+124)//125 for i,d in costs.items()}
    excluded = world['reserved'] | {world['bank'],world['common']} | {h['door'] for h in run['history']}
    return times, sorted(graph.keys()-excluded)


def choose(times,common,candidates,weights):
    # Score only savings for people who switch. Lowest cell ID breaks ties.
    def score(i):
        return sum(weights[h]*max(0,t[common]-t[i]) for h,t in times.items())
    return max(candidates,key=lambda i:(score(i),-i))


def trial(record,world,run,build):
    times,sites = network(world,run)
    common,bank = world['common'],world['bank']
    samples = [f.simulate(record,run,seed,build) for seed in TRAIN]
    demand = {h:sum(a['households'][h]['visits'][3] for a in samples) for h in times}
    sizes = {g['id']:g['end']-g['start'] for g in record['roster']}
    locations = dict(common=common,moved=bank,both=bank,
                     population=choose(times,common,sites,sizes),
                     demand=choose(times,common,sites,demand))
    cases = {}
    for mode,site in locations.items():
        users = sorted(h for h,t in times.items() if mode=='moved' or t[site]<t[common])
        seconds = {h:t[site if h in users else common] for h,t in times.items()}
        rows = []
        for seed in TEST:
            a = f.simulate(record,run,seed,build,supper=seconds)
            visits = {h:v['visits'][3] for h,v in a['households'].items()}
            rows.append(dict(seed=seed,walk=a['walk'],visits=visits,trace=a['trace'],
                             other=sum(visits[h] for h in users),short=a['short'],
                             supper=sum(seconds[h]*v for h,v in visits.items())))
        cases[mode] = dict(site=site,users=users,seconds=seconds,rows=rows)
    print(record['detail'],run['order'],len(sites))
    for mode,a in cases.items():
        rows=a['rows']
        print(mode,a['site'],a['users'],*[round(mean(r[k] for r in rows)/3600,1) for k in ('walk','supper')],
              round(mean(sum(r['visits'].values()) for r in rows),1),round(mean(r['other'] for r in rows),1))
    return dict(source=record['id'],detail=record['detail'],order=run['order'],sizes=sizes,
                candidates=len(sites),demand=demand,cases=cases)


def experiment(build):
    results = []
    for rec,src in zip(f.load(),[*terrain.subsistence.SURVEYS,None],strict=True):
        world=terrain.woods(src) if src else terrain.generic()
        if rec['parent']!=world['parent']:
            raise ValueError('wrong source landscape')
        for run in rec['runs']:
            results.append(trial(rec,world,run,build))
    return results


if __name__=='__main__':
    results=experiment(f.Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD)
    (f.ROOT/'supper.json').write_text(json.dumps(results,separators=(',',':')))
    maps=[]
    for rec in f.load():
        for run in rec['runs']:
            maps.append(dict(w=rec['w'],step=rec['metres'],
                homes=[dict(id=h['id'],site=h['site'],door=h['door'],
                            paths=[r['path'] for r in h['routes']]) for h in run['history']]))
    template=(f.ROOT/'supper_template.html').read_text()
    (f.ROOT/'supper.html').write_text(template.replace('__RESULTS__',json.dumps(results))
                                     .replace('__MAPS__',json.dumps(maps)))
