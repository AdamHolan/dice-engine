"""C7. Matched contact histories through closure and reopening."""
import hashlib
import json
import sys

import supper_links as c6

f=c6.f
CLOSE=61
REOPEN=121
DAYS=180
CHECKS=(60,61,67,75,90,105,120,121,127,135,150,165,180)
ARMS=('open','temporary','closed')


def learned(model,stride):
    return [j if model.counts[i,j] else -1 for i,j in enumerate(model.data[9::stride])]


def simulate(rec,run,case,baseline,build,wide=0,memory="pack4"):
    seed=baseline['seed']
    costs={int(h):v for h,v in case['seconds'].items()}
    t,homes,_=f.bind(rec,run,seed,build,wide,f.membership(rec),False,costs)
    p=t.p
    stride=p.size//4
    users=case['users']
    group=[h in users for h in homes]
    models={name:c6.Contacts(p,homes,users,True,True,memory) for name in ARMS}
    trace=hashlib.sha256()
    snapshots=[]
    for day in range(1,DAYS+1):
        if day in (CLOSE,REOPEN):
            for name,m in models.items():
                if name=='temporary' or (day==CLOSE and name=='closed'):
                    for i,extra in enumerate(group):
                        m.labels[15*i+11]=2 if extra and day==REOPEN else 1
        t.step()
        actions=models['open'].step(t)
        if any(models[k].step(t)!=actions for k in ARMS[1:]):
            raise ValueError('attendance mismatch')
        trace.update(actions)
        active={k:learned(m,stride) for k,m in models.items()}
        if day==60:
            if trace.hexdigest()!=baseline['trace']:
                raise ValueError('C6 trace mismatch')
            initial=active['open']
            unbroken={k:{i for i,j in enumerate(initial) if j>=0} for k in ARMS}
        if day<60:
            continue
        for k in ARMS:
            unbroken[k].intersection_update(i for i,j in enumerate(active[k]) if j==initial[i])
        if day==120:
            at_closure=active
            gained={i:j for i,j in enumerate(active['temporary'])
                    if j>=0 and j!=initial[i] and group[i]!=group[j]}
        if day not in CHECKS:
            continue
        row=dict(day=day)
        for k,m in models.items():
            # Each probe is an independent read of the learned network.
            data=type(m.data).from_buffer_copy(m.data)
            reach,cross,matrix=c6.probe(p,data,homes,users)
            if day==60 and matrix!=baseline['mixedSplit']['news']:
                raise ValueError('C6 news mismatch')
            ties=active[k]
            row[k]=dict(learned=sum(j>=0 for j in ties),
                        original=sum(j>=0 and j==initial[i] for i,j in enumerate(ties)),
                        continuous=len(unbroken[k]),
                        different=sum(a!=b for a,b in zip(ties,active['open'])),
                        bridges=sum(j>=0 and group[i]!=group[j] for i,j in enumerate(ties)),
                        reach=reach,cross=cross,
                        saturated=sum(n>=15 for n in m.counts.values()))
            if day>=120:
                row[k]['returned']=sum(j>=0 and at_closure[k][i]!=j and ties[i]==j
                                        for i,j in enumerate(initial))
                row[k]['gained']=sum(ties[i]==j for i,j in gained.items())
        snapshots.append(row)
    t.validate()
    return dict(seed=seed,trace=trace.hexdigest(),residents=p.n,rows=snapshots)


def experiment(build,memory="pack4"):
    prior=json.loads((f.ROOT/'supper_links.json').read_text())
    out=[]
    for rec in f.load():
        for run in rec['runs']:
            d=prior[len(out)]
            if (rec['id'],run['order'])!=(d['source'],d['order']):
                raise ValueError('wrong C6 source')
            case=d['shared']
            trials=[simulate(rec,run,case,b,build,memory=memory) for b in case['rows']]
            out.append(dict(detail=d['detail'],source=d['source'],order=d['order'],
                            site=case['site'],users=case['users'],trials=trials))
    return out


def summary(data):
    trials=[t for d in data for t in d['trials']]
    print('residents',sum(t['residents'] for t in trials))
    for i,day in enumerate(CHECKS):
        print(day,*[[sum(t['rows'][i][k].get(key,0) for t in trials)
                   for key in ('learned','original','continuous','different','bridges','reach','cross','gained','saturated')]
                  for k in ARMS])


if __name__=='__main__':
    data=experiment(f.Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD)
    summary(data)
    text=json.dumps(data,separators=(',',':'))
    (f.ROOT/'reopening.json').write_text(text)
    template=(f.ROOT/'reopening_template.html').read_text()
    (f.ROOT/'reopening.html').write_text(template.replace('__DATA__',text))
