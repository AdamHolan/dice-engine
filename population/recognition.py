"""Lossless replay of lifetime encounters with dormant ID pages."""
from array import array
import ctypes as c
import json
from random import Random
from pathlib import Path
import sys
import lifetime as l

FIELDS='bytes capacity records dormant lookups hits decisions flat delta'.split()

def replay(build,years,trace,keys):
    events,loc,days=trace
    n=len(keys)
    if len(events)!=n*years*l.YEAR or len(loc)!=len(days)*n or not 1<=n<=2048 or not 1<=years<=100:
        raise ValueError('dimensions')
    buffers=[events,days,loc,array('I',keys)]
    if [x.typecode for x in buffers]!=list('hIHI'):
        raise ValueError('trace types')
    ev,d,p,k=[x.buffer_info()[0] for x in buffers]
    fn=c.CDLL(str(build/'recognition.so')).archive_trial
    fn.argtypes=[c.c_int,c.c_int,c.c_void_p,c.c_int]+[c.c_void_p]*6
    data=(c.c_uint8*(4*n*n))()
    off=(c.c_uint32*(n+1))()
    stats=(c.c_uint64*(years*len(FIELDS)))()
    rc=fn(n,years,ev,len(days),d,p,k,stats,data,off)
    if rc!=1:
        raise ValueError('invalid input' if not rc else f'divergence or invalid event at resident {-rc-1}')
    return [dict(zip(FIELDS,row)) for row in zip(*[iter(stats)]*len(FIELDS))],bytes(data)[:off[n]],list(off)

def measure(build,data,off,final):
    from time import perf_counter_ns
    from statistics import median
    rng=Random(913)
    packed=bytearray()
    starts=array('I',[0])
    queries=[]
    sparse=Random(904).sample(range(1<<20),len(off)-1)
    scattered=0
    for i,(at,end) in enumerate(zip(off,off[1:])):
        ids=[]
        while at<end:
            base=int.from_bytes(data[at:at+2],'little')*128
            n=data[at+2]
            at+=3
            bits=data[at:at+min(n,16)]
            at+=len(bits)
            if n>=16:
                bits=[b for b in range(128) if bits[b//8] & (1<<(b%8))]
            assert len(bits)==n
            ids.extend(base+b for b in bits)
        assert at==end and ids==sorted(set(ids))
        groups={}
        for key in ids:
            g=sparse[key]//128
            groups[g]=groups.get(g,0)+1
            packed.extend(key.to_bytes(3,'little'))
        scattered+=sum(3+min(16,n) for n in groups.values())
        starts.append(len(packed))
        if ids and len(ids)<len(off)-1:
            present=set(ids)
            for _ in range(32):
                miss=rng.randrange(len(off)-1)
                while miss in present:
                    miss=rng.randrange(len(off)-1)
                queries.extend([(i,rng.choice(ids)),(i,miss)])
    assert len(packed)==3*final['dormant'] and len(data)==final['bytes']
    rng.shuffle(queries)
    q=array('I',(v for pair in queries for v in pair))
    fn=c.CDLL(str(build/'recognition.so')).archive_reads
    fn.argtypes=[c.c_int,c.c_char_p,c.c_void_p,c.c_void_p,c.c_uint]
    fn.restype=c.c_uint64
    results={'scattered_bytes':scattered,'queries':len(queries)}
    for mode,(blob,index) in enumerate(((data,array('I',off)),(bytes(packed),starts))):
        args=(mode,blob,index.buffer_info()[0],q.buffer_info()[0],len(queries))
        samples=[]
        for _ in range(7):
            start=perf_counter_ns()
            hits=fn(*args)
            samples.append((perf_counter_ns()-start)/len(queries))
            assert 2*hits==len(queries)
        results[['pages_ns','sorted_ns'][mode]]=round(median(samples),1)
    return results

def main(build,cache=None):
    n=l.N
    baseline=json.loads((l.ROOT/'lifetime.json').read_text())
    results={}
    for name in ('settled','mobile'):
        if cache:
            events=array('h')
            with (cache/name).open('rb') as f:
                events.fromfile(f,n*l.YEAR*l.YEARS)
            moves=l.placements(l.schedule(build)[0],name=='mobile')
            trace=events,array('H',(x for row in moves.values() for x in row)),array('I',moves)
        else:
            trace=l.stream(build,name=='mobile')
        results[name]={}
        keys=list(range(n))
        for order in ('local','shuffled'):
            if order=='shuffled':
                Random(735).shuffle(keys)
            series,data,off=replay(build,l.YEARS,trace,keys)
            for a,b in zip(series,baseline[name]['series']['permanent'],strict=True):
                assert all(a[k]==b[k] for k in ('records','dormant','decisions'))
            print(name,order,series[-1],flush=True)
            results[name][order]=dict(series=series,bench=measure(build,data,off,series[-1]))
            print(results[name][order]['bench'],flush=True)
    (l.ROOT/'recognition.json').write_text(json.dumps(results)+'\n')

if __name__=='__main__':
    main(*map(Path,sys.argv[1:]))
