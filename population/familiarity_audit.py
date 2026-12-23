"""Exact adaptive versus fixed C8 counts. All inputs are disposable."""
import ctypes as c
import json
from pathlib import Path
from statistics import median
from time import perf_counter_ns
import sys

import forgetting as fg
import merge_audit as merge

f=fg.f
Byte=fg.Byte
SLOTS=(2,4,6,8,12,16)


def kernel(build):
    fn=c.CDLL(str(build/'familiarity-audit.so')).audit_replay
    fn.argtypes=[fg.U]*4+[fg.V]*4
    fn.restype=c.c_int
    return fn


def adaptive(fn,n,trace,policy,slots):
    out=(Byte*len(trace))()
    final=(Byte*(n*n))()
    stats=(fg.U*3)()
    if len(trace)%n or not fn(n,len(trace)//n,policy,slots,trace,out,final,stats):
        raise ValueError('bad trace or allocation failure')
    return bytes(out),bytes(final),list(stats)


def reference(lib,n,trace,policy):
    fn=fg.kernel(lib)
    memory=(Byte*(64*n))()
    out=(Byte*len(trace))()
    if not fn(policy,n,len(trace)//n,trace,memory,out,None):
        raise ValueError('invalid reference')
    final=bytes((memory[i*64+j//2]>>(4*(j%2)))&15 for i in range(n) for j in range(n))
    return bytes(out),final


def capped(n,trace,limit):
    counts=[bytearray(n+1) for _ in range(n)]
    out=bytearray(len(trace))
    for k,peer in enumerate(trace):
        best=out[k-n] if k>=n else 0
        if peer:
            row=counts[k%n]
            row[peer]=min(limit,row[peer]+1)
            if row[peer]>=row[best]:
                best=peer
        out[k]=best
    return bytes(out)


def news(p,homes,users,choice):
    copy=type(p.data).from_buffer_copy(p.data)
    for i,j in enumerate(choice[-p.n:]):
        if j:
            copy[i*(p.size//4)+9]=j-1
    return fg.c6.probe(p,copy,homes,users)


def inputs(build):
    prior=json.loads((f.ROOT/'reopening.json').read_text())
    cases=json.loads((f.ROOT/'supper_links.json').read_text())
    for i,rec in enumerate(f.load()):
        for j,run in enumerate(rec['runs']):
            case=cases[2*i+j]['shared']
            for base in prior[2*i+j]['trials']:
                p,homes,streams,active=fg.traces(rec,run,case,base,build,0)
                for k,trace in streams.items():
                    yield p.n,trace,(p,homes,case['users'],active[k])
    t=merge.setup(128*32,255,build)
    for _ in range(t.days):
        t.step()
    t.validate()
    for days in (180,255):
        for base in range(0,t.p.n,128):
            trace=b''.join(bytes(t.meetings[i:i+128]) for i in range(base,base+days*t.p.n,t.p.n))
            yield 128,trace,None


def audit(build):
    lib=c.CDLL(str(build/'population.so'))
    fn=kernel(build)
    groups={}
    streams=[]
    for n,trace,source in inputs(build):
        streams.append((n,trace))
        key=f'{n}x{len(trace)//n}'
        if key not in groups:
            groups[key]=dict(rows=0,days=len(trace)//n,arms=0,
                policies=[dict(active=0,strong=0,extra=0,threebit=0,
                               variants={str(s):[0,0] for s in SLOTS}) for _ in range(2)],
                capped={str(m):dict(different=0,last=0,reach=0,cross=0,changed_grids=0) for m in (3,7,15)})
        g=groups[key]
        g['rows']+=n
        g['arms']+=1
        for policy,summary in enumerate(g['policies']):
            base,final=reference(lib,n,trace,policy)
            summary['active']+=sum(map(bool,final))
            summary['strong']+=sum(v>=4 for v in final)
            summary['extra']+=sum(v//4 for v in final)
            summary['threebit']+=sum(v>=8 for v in final)
            for slots in SLOTS:
                out,decoded,(size,spill,used)=adaptive(fn,n,trace,policy,slots)
                if out!=base or final!=decoded or used!=sum(map(bool,final)):
                    raise ValueError('lossy replay')
                variant=summary['variants'][str(slots)]
                variant[0]+=size
                variant[1]+=spill
            if policy:
                continue
            if source:
                p,homes,users,active=source
                if base!=active:
                    raise ValueError('C7 replay mismatch')
                original=news(p,homes,users,base)
            for m in (3,7,15):
                results=g['capped'][str(m)]
                choice=capped(n,trace,m)
                if m==15 and choice!=base:
                    raise ValueError('scalar replay mismatch')
                results['different']+=sum(a!=b for a,b in zip(choice,base))
                results['last']+=sum(a!=b for a,b in zip(choice[-n:],base[-n:]))
                if source:
                    reach,cross,grid=original if choice[-n:]==base[-n:] else news(p,homes,users,choice)
                    results['reach']+=reach
                    results['cross']+=cross
                    results['changed_grids']+=grid!=original[2]
    for g in groups.values():
        for row in g['capped'].values():
            if not row['reach']:
                row.update(reach=None,cross=None,changed_grids=None)
    return groups,streams


def benchmark(build,streams):
    lib=c.CDLL(str(build/'population.so'))
    baseline=fg.kernel(lib)
    fn=kernel(build)
    out=(Byte*(128*255))()
    mem=(Byte*(128*64))()
    stats=(fg.U*3)()
    total=sum(len(t) for _,t in streams)
    timing=[]
    for policy in (0,1):
        samples={s:[] for s in (0,*SLOTS)}
        for turn in range(8):
            order=list(samples)
            for s in order[turn:]+order[:turn]:
                start=perf_counter_ns()
                for n,t in streams:
                    ok=(fn(n,len(t)//n,policy,s,t,out,None,stats) if s else
                        baseline(policy,n,len(t)//n,t,mem,out,None))
                    if not ok:
                        raise ValueError('benchmark failed')
                if turn:
                    samples[s].append((perf_counter_ns()-start)/total)
        timing.append({str(s):round(median(times),2) for s,times in samples.items()})
    return timing


if __name__=='__main__':
    build=Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD
    groups,streams=audit(build)
    timing=benchmark(build,streams)
    (f.ROOT/'familiarity_audit.json').write_text(json.dumps(dict(groups=groups,ns=timing),indent=2)+'\n')
    for name,g in groups.items():
        print(name,g['rows'],g['capped'])
        for p in g['policies']:
            print('counts',*[round(p[k]/g['rows'],2) for k in ('active','strong','threebit')],
                  'bytes',*[round(size/g['rows'],2) for size,spill in p['variants'].values()])
    print(timing)
