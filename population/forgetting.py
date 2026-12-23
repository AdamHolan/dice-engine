"""C8. Replay the same C7 encounters under six familiarity policies."""
import ctypes as c
import hashlib
import json
import sys
from statistics import median
from time import perf_counter_ns

import reopening as r

c6,f=r.c6,r.f
POLICIES=('Cumulative','60-day fade','30-day fade','Eight slots','Eight fading','Two tiers')
CHECKS=(60,120,150,180)
U,V,Byte=c6.U,c6.V,c6.Byte


def kernel(lib):
    lib.familiarity_width.argtypes=[U]
    lib.familiarity_width.restype=U
    fn=lib.familiarity_replay
    fn.argtypes=[U,U,U,V,V,V,V]
    fn.restype=c.c_int
    return fn


def traces(rec,run,case,baseline,build,wide):
    t,homes,_=f.bind(rec,run,baseline['seed'],build,wide,f.membership(rec),False,
                     {int(h):v for h,v in case['seconds'].items()})
    users=case['users']
    models={k:c6.Contacts(t.p,homes,users,True,True) for k in r.ARMS}
    streams={k:bytearray() for k in models}
    active={k:bytearray() for k in models}
    digest=hashlib.sha256()
    for day in range(1,r.DAYS+1):
        t.step()
        for name,m in models.items():
            if day in (r.CLOSE,r.REOPEN):
                split=name=='open' or (name=='temporary' and day>=r.REOPEN)
                for i,h in enumerate(homes):
                    m.labels[15*i+11]=2 if split and h in users else 1
            actions=m.step(t)
            if name=='open':
                expected=actions
                digest.update(actions)
            elif actions!=expected:
                raise ValueError('different attendance')
            streams[name].extend(m.last_meetings)
            active[name].extend(j+1 for j in r.learned(m,t.p.size//4))
    t.validate()
    if digest.hexdigest()!=baseline['trace']:
        raise ValueError('C7 action mismatch')
    return t.p,homes,{k:bytes(v) for k,v in streams.items()},active


def replay(lib,n,trace,policy):
    fn=kernel(lib)
    width=lib.familiarity_width(policy)
    memory=(Byte*(width*n))()
    out=(Byte*len(trace))()
    required=(Byte*len(trace))()
    if not n or len(trace)%n or not fn(policy,n,len(trace)//n,trace,memory,out,required):
        raise ValueError('bad encounter trace')
    return bytes(out),bytes(required)


def reunions(trace,n):
    # Opportunities defined by observed encounters alone, shared by all policies.
    last={}
    result=[]
    for k,peer in enumerate(trace):
        if peer:
            key=(k%n,peer)
            if key in last and k-last[key]>30*n:
                result.append(k)
            last[key]=k
    return result


def measure(p,homes,users,trace,choices,control,events,required):
    n=p.n
    stride=p.size//4
    group=[h in users for h in homes]
    initial=choices[59*n:60*n]
    end_close=choices[119*n:120*n]
    checkpoints=[]
    for day in CHECKS:
        selected=choices[(day-1)*n:day*n]
        ref=control[(day-1)*n:day*n]
        data=type(p.data).from_buffer_copy(p.data)
        for i,peer in enumerate(selected):
            if peer:
                data[i*stride+9]=peer-1
        reach,cross,_=c6.probe(p,data,homes,users)
        checkpoints.append(dict(day=day,learned=sum(map(bool,selected)),
            original=sum(bool(a) and a==b for a,b in zip(initial,selected)),
            returned=sum(bool(a) and a!=b and a==d for a,b,d in zip(initial,end_close,selected)) if day>120 else 0,
            different=sum(a!=b for a,b in zip(selected,ref)),
            bridges=sum(bool(j) and group[i]!=group[j-1] for i,j in enumerate(selected)),
            reach=reach,cross=cross))
    return dict(rows=checkpoints,opportunities=len(events),
                required=sum(required[k] for k in events),
                already=sum(choices[k-n]==trace[k] for k in events),
                revived=sum(choices[k-n]!=trace[k] and choices[k]==trace[k] for k in events))


def experiment(build,wide=0):
    prior=json.loads((f.ROOT/'reopening.json').read_text())
    cases=json.loads((f.ROOT/'supper_links.json').read_text())
    trials=[]
    inputs=[]
    for i,rec in enumerate(f.load()):
        for j,run in enumerate(rec['runs']):
            d=prior[2*i+j]
            case=cases[2*i+j]['shared']
            if (rec['id'],run['order'],case['site'],case['users'])!=(d['source'],d['order'],d['site'],d['users']):
                raise ValueError('source mismatch')
            for base in d['trials']:
                p,homes,streams,active=traces(rec,run,case,base,build,wide)
                trial=dict(detail=d['detail'],order=d['order'],seed=base['seed'],n=p.n,
                           hashes={k:hashlib.sha256(v).hexdigest() for k,v in streams.items()},results=[])
                events=reunions(streams['temporary'],p.n)
                inputs.extend((p.n,ts) for ts in streams.values())
                for policy in range(len(POLICIES)):
                    values={k:replay(p.lib,p.n,v,policy) for k,v in streams.items()}
                    metrics={}
                    for k,(choices,required) in values.items():
                        if policy==0 and choices!=active[k]:
                            raise ValueError('C7 contact mismatch')
                        metrics[k]=measure(p,homes,case['users'],streams[k],choices,values['open'][0],
                                           events if k=='temporary' else [],required)
                        if policy==0:
                            for row in metrics[k]['rows']:
                                old=base['rows'][r.CHECKS.index(row['day'])][k]
                                if any(old[key]!=row[key] for key in ('learned','original','different','bridges','reach','cross')):
                                    raise ValueError('C7 checkpoint mismatch')
                    trial['results'].append(metrics)
                trials.append(trial)
    return dict(policies=POLICIES,widths=[p.lib.familiarity_width(i) for i in range(len(POLICIES))],
                trials=trials),inputs,p.lib


def benchmark(lib,inputs):
    fn=kernel(lib)
    memory=(Byte*(128*64))()
    out=(Byte*(128*r.DAYS))()
    samples=[[] for _ in POLICIES]
    total=sum(len(v) for _,v in inputs)
    for iteration in range(8):
        for j in range(len(POLICIES)):
            policy=(j+iteration)%len(POLICIES)
            start=perf_counter_ns()
            for n,trace in inputs:
                if not fn(policy,n,r.DAYS,trace,memory,out,None):
                    raise ValueError('benchmark replay failed')
            if iteration:
                samples[policy].append((perf_counter_ns()-start)/total)
    return [round(median(s),2) for s in samples]


if __name__=='__main__':
    data,inputs,lib=experiment(f.Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD)
    data['ns']=benchmark(lib,inputs)
    text=json.dumps(data,separators=(',',':'))
    (f.ROOT/'forgetting.json').write_text(text)
    for i,name in enumerate(POLICIES):
        temp=[t['results'][i]['temporary'] for t in data['trials']]
        print(name,data['ns'][i],{k:sum(t['rows'][-1][k] for t in temp) for k in temp[0]['rows'][-1] if k!='day'},
              [sum(t[k] for t in temp) for k in ('opportunities','already','revived','required')])
    template=(f.ROOT/'forgetting_template.html').read_text()
    (f.ROOT/'forgetting.html').write_text(template.replace('__DATA__',text))
