"""Disposable lifetime study on recorded activity schedules."""
from array import array
import ctypes as c
import json
from pathlib import Path
from random import Random
import sys

import lasting as l

YEAR=360
YEARS=80
N=2048
ROOT=Path(__file__).resolve().parent
MODES=('permanent','current','one_year','five_years','cap8','cap32','cap64')


def schedule(build,n=N):
    t=l.audit.setup(n,180,build)
    homes=t.p.data[::16]
    excluded=[t.p.data[16*i+10:16*i+12] for i in range(n)]
    labels=[]
    for _ in range(180):
        t.step()
        labels.append(bytes(t.visits[15*i+3*a-1] if a else 0 for i,a in enumerate(t.actions)))
    t.validate()
    return homes,excluded,labels


def placements(homes,travel,years=YEARS):
    n=len(homes)
    towns=n//128
    pos=list(range(n))
    changes={1:pos.copy()}
    for b in range(0,towns,2):
        start=b*128
        selected=Random(733+b).sample(sorted(set(homes[start:start+128])),3)
        for i in range(start,start+128):
            if homes[i] in selected:
                pos[i],pos[i+128]=pos[i+128],pos[i]
    changes[121]=pos
    pos=list(range(n))
    changes[241]=pos
    if travel:
        # Each slot has the same household size in every town. Exchange
        # whole households with new partners and slots each year.
        roster=sorted(set(homes[:128]))
        for year in range(1,years):
            rng=Random(45000+year)
            order=list(range(towns))
            rng.shuffle(order)
            inv=[0]*n
            for i,slot in enumerate(pos):
                inv[slot]=i
            pos=pos.copy()
            for a,b in zip(order[::2],order[1::2]):
                selected=rng.sample(roster,3)
                for k in range(128):
                    if homes[k] in selected:
                        x,y=128*a+k,128*b+k
                        pos[inv[x]],pos[inv[y]]=y,x
            changes[year*YEAR+1]=pos
    return changes


def stream(build,travel,years=YEARS,n=N):
    homes,excluded,labels=schedule(build,n)
    changes=placements(homes,travel,years)
    events=array('h')
    locations=array('H')
    ids=range(n)
    for day in range(1,years*YEAR+1):
        if day in changes:
            loc=changes[day]
            locations.extend(loc)
        events.extend(l.meetings(ids,loc,labels[(day-1)%180],homes,excluded,day))
    return events,locations,array('I',changes)


FIELDS='records dormant active same decisions matches missed extra no_meeting unused no_switch early early_no_meeting early_unused early_no_switch switches changed'.split()


def replay(build,n,years,events,locations,days):
    if len(events)!=n*years*YEAR or len(locations)!=len(days)*n:
        raise ValueError('invalid dimensions')
    kernel=c.CDLL(str(build/'lifetime.so')).lifetime
    kernel.argtypes=[c.c_int,c.c_int,c.c_void_p,c.c_int,c.c_void_p,c.c_void_p,c.c_void_p]
    kernel.restype=c.c_int
    out=(c.c_uint64*(len(FIELDS)*years*len(MODES)))()
    if not kernel(n,years,events.buffer_info()[0],len(days),days.buffer_info()[0],
                  locations.buffer_info()[0],out):
        raise ValueError('invalid replay')
    records=iter(out)
    rows={m:[] for m in MODES}
    for _ in range(years):
        for mode in MODES:
            rows[mode].append(dict(zip(FIELDS,records)))
    return rows


def ablations(build,events,loc,days,ids,n=N,years=YEARS):
    if len(events)!=n*years*YEAR or len(loc)!=len(days)*n:
        raise ValueError('invalid dimensions')
    fn=c.CDLL(str(build/'lifetime.so')).ablate
    fn.argtypes=[c.c_int,c.c_int,c.c_void_p,c.c_int,c.c_void_p,c.c_void_p,c.c_int,c.c_void_p]
    fn.restype=c.c_int
    result=[]
    for i in ids:
        out=(c.c_uint64*6)()
        if not fn(n,years,events.buffer_info()[0],len(days),days.buffer_info()[0],
                  loc.buffer_info()[0],i,out):
            raise ValueError('invalid ablation')
        result.append(dict(zip(('resident','records','unchanged','direct','early','early_unchanged','late'),[i,*out])))
    return result


def run(build,cache=None):
    report={}
    for travel,name in enumerate(('settled','mobile')):
        if cache:
            events=array('h')
            with (cache/name).open('rb') as src:
                events.fromfile(src,N*YEAR*YEARS)
            moves=placements(schedule(build)[0],travel)
            locations=array('H',(slot for row in moves.values() for slot in row))
            days=array('I',moves)
        else:
            events,locations,days=stream(build,travel)
        rows=replay(build,N,YEARS,events,locations,days)
        for m,series in rows.items():
            print(name,m,[round(series[i-1]['records']/N,1) for i in (1,5,10,20,40,60,80)],
                  round(sum(r['same'] for r in series)*100/(N*YEARS*YEAR),2),
                  sum(r['matches'] for r in series),sum(r['decisions'] for r in series),flush=True)
        print(rows['permanent'][-1],flush=True)
        ids=sorted(Random(305).sample(range(N),64))
        sample=ablations(build,events,locations,days,ids)
        print(name,{k:sum(x[k] for x in sample) for k in sample[0]},flush=True)
        report[name]=dict(series=rows,sample=sample)
        del events
    return report


def render(data):
    template=(ROOT/'lifetime_template.html').read_text()
    (ROOT/'lifetime.html').write_text(template.replace('__DATA__',json.dumps(data,separators=(',',':'))))


if __name__=='__main__':
    data=run(Path(sys.argv[1]),Path(sys.argv[2]) if len(sys.argv)>2 else None)
    (ROOT/'lifetime.json').write_text(json.dumps(data,separators=(',',':')))
    render(data)
