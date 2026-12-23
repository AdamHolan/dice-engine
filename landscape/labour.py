"""C2b.7. Treedale adapter for the native work calculator."""
import base64
import ctypes as c
import hashlib
import json
import sqlite3
import struct
import sys
import zlib
from collections import defaultdict
from subsistence import ROOT, CELL, NAMES, RADII, W, MINIMUM, trial, connected

PROFILE=json.loads((ROOT/'labour.json').read_text())
NAMES=NAMES+['Larger mixed patches']


class Rates(c.Structure):
    _fields_=[(k,c.c_double) for k in ('hours_per_day walk_speed loaded_speed food_mass payload '
              'establish_per_ha tend_per_ha harvest_per_ha cut_hours rounds transfer_km').split()]


class Plot(c.Structure):
    _fields_=[(k,c.c_double) for k in 'area food distance sites'.split()]


class Work(c.Structure):
    _fields_=[(k,c.c_double) for k in 'setup tending harvest walking carrying loads visits peak total food area'.split()]


def engine(path):
    fn=c.CDLL(str(path)).labour
    fn.restype=c.c_int
    fn.argtypes=[c.POINTER(Rates),c.POINTER(Plot),c.c_uint32,c.c_double,c.c_double,c.c_int,c.POINTER(Work)]
    return fn


def calculate(fn,plots,first,cut=0,cut_distance=0,rates=None):
    spec=PROFILE['rates'] if rates is None else rates
    if set(spec)!={k for k,_ in Rates._fields_}:
        raise ValueError('invalid rates')
    model=Rates(**spec)
    work=Work()
    if not fn(c.byref(model),(Plot*len(plots))(*plots),len(plots),cut,cut_distance,first,c.byref(work)):
        raise ValueError('invalid rates or plot beyond walking budget')
    return {k:round(getattr(work,k),5) for k,_ in Work._fields_}


def source(meta):
    with sqlite3.connect((ROOT/'subsistence.sqlite').as_uri()+'?mode=ro',uri=True) as db:
        parent,blob=db.execute('SELECT parent,result FROM runs WHERE id=?',(meta['snapshot'],)).fetchone()
    raw=zlib.decompress(blob)
    if parent!=meta['id'] or hashlib.sha256(b'C2b.6/1'+parent.encode()+raw).hexdigest()!=meta['snapshot']:
        raise ValueError('C2b.6 snapshot mismatch')
    return list(CELL.iter_unpack(raw))


def batches(groups,slots,cells,pooled,offset=(0,0)):
    # Large patches get their own visit. Nearby fragments can share a work
    # round within 50 m blocks. This affects labour only, never parcel shapes.
    sums=defaultdict(lambda:[0,0,0,0])
    for n,g in enumerate(groups):
        block={((i%W+offset[0])//10,(i//W+offset[1])//10) for i in g} if pooled and len(g)<MINIMUM else set()
        key=next(iter(block)) if len(block)==1 else n
        a=sums[key]
        a[0]+=len(g)
        a[1]+=sum(PROFILE['food_per_ha'][slots[i]-1] for i in g)
        a[2]+=sum(cells[i][0] for i in g)
        a[3]+=1
    return [Plot(n/400,food/400,walk/n/1000,sites) for n,food,walk,sites in sums.values()]


def policies(cells,radius):
    options=trial(cells,radius)[1]
    for k,m in enumerate(options):
        slots=dict(struct.iter_unpack('<IB',base64.b64decode(m['mask'])))
        groups=connected(set(slots))
        yield groups,slots,m['cut']
    large=[g for g in groups if len(g)>=MINIMUM]
    yield large,{i:slots[i] for g in large for i in g},0


STRESS=[("Baseline",1,1),("Yield −20%",.8,1),("Double carry capacity",1,2)]

def analyse(fn,meta):
    cells=source(meta)
    cut=[c[0] for c in cells if c[4]]
    cut_distance=sum(cut)/len(cut)/1000 if cut else 0
    cases=[]
    for radius in RADII:
        rows=[]
        for groups,slots,cuts in policies(cells,radius):
            row=dict(patches=len(groups),cuts=cuts,small=sum(len(g)<MINIMUM for g in groups),plans=[])
            for pooled in (False,True):
                plots=batches(groups,slots,cells,pooled)
                scenarios=[]
                for _,factor,payload in STRESS:
                    variant=[Plot(a.area,a.food*factor,a.distance,a.sites) for a in plots]
                    rates=dict(PROFILE['rates'],payload=PROFILE['rates']['payload']*payload)
                    scenarios.append([calculate(fn,variant,first,cuts,cut_distance,rates)
                                      for first in (True,False)])
                row['plans'].append(dict(batches=len(plots),scenarios=scenarios))
            rows.append(row)
        cases.append(rows)
    return dict(seed=meta['seed'],parent=meta['snapshot'],cases=cases)


def main(path):
    fn=engine(path)
    maps=[analyse(fn,m) for m in json.loads((ROOT/'subsistence.json').read_text())]
    report=dict(profile=PROFILE,stress=STRESS,names=NAMES,radii=RADII,maps=maps)
    payload=json.dumps(report,separators=(',',':'))
    key=hashlib.sha256(payload.encode()).hexdigest()
    with sqlite3.connect(ROOT/'labour.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS trials(id TEXT PRIMARY KEY, report TEXT)')
        db.execute('INSERT OR IGNORE INTO trials VALUES(?,?)',(key,payload))
        if db.execute('SELECT report FROM trials WHERE id=?',(key,)).fetchone()[0]!=payload:
            raise ValueError('replay mismatch')
    (ROOT/'labour_results.json').write_text(payload)
    html=(ROOT/'labour_template.html').read_text().replace('__LABOUR__',payload)
    (ROOT/'labour.html').write_text(html)
    for m in maps:
        for i,row in enumerate(m['cases'][2]):
            solo,shared=row['plans']
            w,annual=shared['scenarios'][0]
            print(m['seed'],NAMES[i],row['patches'],shared['batches'],
                  'food, first, annual, peak, saved',*[round(v,1) for v in
                  (w['food'],w['total'],annual['total'],w['peak'],solo['scenarios'][0][0]['total']-w['total'])])


if __name__=='__main__':
    main(sys.argv[1])
