"""C3. Two disposable source adapters and a shared incremental placer."""
import base64
import ctypes as c
import hashlib
import json
import math
from statistics import mean
import sqlite3
import sys
from pathlib import Path

import glade
import subsistence
import terrain

ROOT=Path(__file__).resolve().parent
PROFILES=json.loads((ROOT/'settlement_profiles.json').read_text())
GENERIC='4414268328290ae69dc7b684c17a2834b1d8cab65ad601270b2de0c8cdfc31f2'
I=c.c_int


class Tile(c.Structure):
    _fields_=[(k,c.c_uint8) for k in ('blocked','reserved','friction','quality')]


class Result(c.Structure):
    _fields_=[(k,I) for k in 'site door score considered unsuitable conflicts disconnected example_conflict example_blocked runner second'.split()]


def library(path):
    fn=c.CDLL(str(path)).settle
    fn.argtypes=[I,I,I,c.POINTER(Tile),I,I,I,I,c.POINTER(I),c.POINTER(I),c.POINTER(I),c.POINTER(Result)]
    fn.restype=I
    return fn


def square(i,w,r):
    return [i+dx+dy*w for dy in range(-r,r+1) for dx in range(-r,r+1)]


def gap(a,b,w):
    return max(abs(a%w-b%w),abs(a//w-b//w))


def members(profile):
    # Assign explicit, stable IDs before choosing arrival order. Ranges are
    # half-open. No later operation derives a household from resident position.
    people=sum(profile['sizes'])
    if any(n<=0 for n in profile['sizes']) or not people:
        raise ValueError('invalid household')
    result=[]
    first=0
    for j,(n,weights) in enumerate(zip(profile['sizes'],profile['priorities'],strict=True)):
        result.append(dict(id=j+1,start=first,end=first+n,weights=weights))
        first+=n
    return result


def woods(record):
    data=subsistence.load(record)
    samples=list(glade.RECORD.iter_unpack(data))
    origin=[int(k*1000)-1000 for k in glade.PROPOSAL['oak']]
    # Mature crown candidates and local walking access from C2b.5.
    quality=[round(.60*t[4]+.40*(100-t[6])) if t[10]>=50 and t[4]>=65 else 0 for t in samples]
    prior=[a['centre'] for a in record['areas'][:7]]
    fields=[a['centre'] for a in record['areas'][7:]]
    reserved=set(square(glade.OAK,glade.W,5))
    for f in fields:
        reserved.update(square(f,glade.W,12))
    return dict(name='woods',detail=record['seed'],parent=record['id'],w=glade.W,h=glade.W,
                metres=5,origin=origin,common=glade.OAK,bank=record['bank'],fields=fields,
                prior=prior,reserved=reserved,quality=quality,water=[s[2] for s in samples],
                friction=[s[6] for s in samples],cover=[s[3] for s in samples],
                trees=[(i,t[8],t[9],t[10]) for i,t in enumerate(samples) if t[10]])


def generic():
    seed,data=terrain.load(ROOT/'snapshots.sqlite',GENERIC)
    return from_terrain(seed,data)


def from_terrain(seed,data):
    s=terrain.fields(data)
    w=terrain.W
    dry=[i for i,v in enumerate(s['water']) if not v]
    mid=terrain.COUNT//2
    common=max(dry,key=lambda i:s['home'][i]-gap(i,mid,w))
    # Limit task choices to the component of the meeting place.
    queue=[common]
    seen=set(queue)
    banks=[]
    for i in queue:
        for j in (i+1,i-1,i+w,i-w):
            if not 0<=j<terrain.COUNT or gap(i,j,w)>1:
                continue
            if s['water'][j]:
                banks.append(i)
            elif j not in seen:
                seen.add(j)
                queue.append(j)
    bank=min(banks,key=lambda i:gap(i,common,w))
    field=max((i for i in queue if min(gap(i,t,w) for t in (common,bank))>=12),key=lambda i:s['field'][i]-.16*gap(i,common,w))
    reserved=set(square(common,w,2)+square(field,w,2))
    return dict(name='control',detail=seed,parent=terrain.identity(seed,data),w=w,h=terrain.H,metres=terrain.STEP,
                origin=[0,0],common=common,bank=bank,fields=[field],prior=[],reserved=reserved,
                quality=s['home'],water=s['water'],friction=s['travel'],cover=s['woods'],trees=[])


def walk(prev,k,n,door,target,step,tiles,w):
    path=[door]
    effort=length=0
    while path[-1]!=target:
        i=path[-1]
        j=prev[k*n+i]
        if j<0 or gap(i,j,w)!=1 or len(path)>n:
            raise ValueError('invalid predecessor')
        diagonal=i%w!=j%w and i//w!=j//w
        cm=step*(141 if diagonal else 100)
        effort+=cm*(200+tiles[i].friction+tiles[j].friction)//200
        length+=cm
        path.append(j)
    return dict(to=target,path=path,cm=length,effort=effort)


def place(fn,world,reverse=False,isolated=False,*,order=None,unrestricted=False,profile=None):
    name=world['name']
    if profile is None:
        profile=PROFILES[name]
    roster=members(profile)
    if order is not None:
        if sorted(order)!=list(range(1,len(roster)+1)):
            raise ValueError("invalid arrival order")
        roster=[roster[i-1] for i in order]
    w,h,step=world['w'],world['h'],world['metres']
    n=w*h
    radius=profile['envelope_m']//(2*step)
    tiles=(Tile*n)()
    candidates=[]
    for i,t in enumerate(tiles):
        t.blocked=int(bool(world['water'][i]))
        t.reserved=int(i in world['reserved'] or i==world['bank'])
        t.friction=world['friction'][i]
        if world['quality'][i]:
            candidates.append(i)
    initial=bytes(tiles) if isolated else None
    log=[]
    for group in (reversed(roster) if reverse else roster):
        if isolated:
            tiles=(Tile*n).from_buffer_copy(initial)
        j=group['id']-1
        prior=world['prior'][j] if world['prior'] and not unrestricted else world['common']
        targets=[world['common'],world['bank'],world['fields'][j%len(world['fields'])]]
        for i in candidates:
            tiles[i].quality=world['quality'][i] if unrestricted or gap(i,prior,w)*step<=profile['search_m'] else 0
        r=Result()
        count=len(targets)
        prev=(I*(n*count))()
        if len(group['weights'])!=count or not fn(w,h,step,tiles,radius,prior,0 if unrestricted else profile['prior_cost'],
                                count,(I*count)(*targets),(I*count)(*group['weights']),prev,c.byref(r)):
            raise ValueError('invalid search')
        row={k:getattr(r,k) for k,_ in Result._fields_}
        row.update(id=group['id'],preferred=prior,targets=targets,routes=[],footprint=[])
        log.append(row)
        if r.site<0:
            continue
        row['footprint']=square(r.site,w,radius)
        for i in row['footprint']:
            tiles[i].blocked=2
        for k,target in enumerate(targets):
            route=walk(prev,k,n,r.door,target,step,tiles,w)
            row['routes'].append(route)
            path=route['path']
            for i in path:
                tiles[i].reserved=1
            for a,b in zip(path,path[1:]):
                tiles[a//w*w+b%w].reserved=1
                tiles[b//w*w+a%w].reserved=1
    return dict(order='Reverse' if reverse else 'Forward',history=log)


def compare(runs,w,step):
    a,b=({p['id']:p for p in r['history']} for r in runs)
    moved=[i for i in a if a[i]['site']!=b[i]['site']]
    delta={i:round(step*math.hypot(a[i]['site']%w-b[i]['site']%w,
                    a[i]['site']//w-b[i]['site']//w),1) for i in a if min(a[i]['site'],b[i]['site'])>=0}
    occupied=[{j for p in history.values() for j in p['footprint']} for history in (a,b)]
    centres=[{p['site'] for p in history.values() if p['site']>=0} for history in (a,b)]
    return dict(moved=moved,delta=delta,shared_centres=len(centres[0]&centres[1]),
                shared_cells=len(occupied[0]&occupied[1]),cells=[len(s) for s in occupied],
                mean_walks=[[round(mean(p['routes'][k]['cm']/100 for p in group.values()
                                      if p['site']>=0),1) for k in range(3)] if taken else []
                            for group,taken in zip((a,b),centres)])


def evidence(runs,solo,w):
    # Replay the original best choice against the later allocation.
    for run in runs:
        occupied={}
        paths={}
        for event in run['history']:
            ident=event['id']
            original=solo[ident-1]
            overlaps={occupied[i] for i in original['footprint'] if i in occupied}
            routes={paths[i] for i in original['footprint'] if i in paths}
            event['solo']=original['site']
            event['prior_homes']=sorted(overlaps)
            event['prior_paths']=sorted(routes)
            for i in event['footprint']:
                occupied[i]=ident
            for route in event['routes']:
                path=route['path']
                for i in path:
                    paths.setdefault(i,ident)
                for a,b in zip(path,path[1:]):
                    paths.setdefault(a//w*w+b%w,ident)
                    paths.setdefault(b//w*w+a%w,ident)


def experiment(fn,world):
    runs=[place(fn,world,rev) for rev in (False,True)]
    evidence(runs,place(fn,world,isolated=True)['history'],world['w'])
    profile=PROFILES[world['name']]
    record={k:world[k] for k in ('name','detail','parent','w','h','metres','origin','common','bank','fields')}
    record.update(version='C3.1',profile=profile,roster=members(profile),runs=runs,
                  comparison=compare(runs,world['w'],world['metres']))
    return record


def main(path):
    fn=library(path)
    atlas=[]
    summary=[]
    with sqlite3.connect(ROOT/'settlement.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS trials(id TEXT PRIMARY KEY,parent TEXT,result TEXT)')
        for rec in [*subsistence.SURVEYS,None]:
            world=woods(rec) if rec else generic()
            result=experiment(fn,world)
            text=json.dumps(result,separators=(',',':'))
            digest=hashlib.sha256(text.encode()).hexdigest()
            db.execute('INSERT OR IGNORE INTO trials VALUES(?,?,?)',(digest,world['parent'],text))
            saved,=db.execute('SELECT result FROM trials WHERE id=?',(digest,)).fetchone()
            if saved!=text:
                raise ValueError('settlement replay mismatch')
            result['id']=digest
            summary.append(result)
            print(result['name'],result['detail'],result['comparison'])

            layers=bytes(world['water'])+bytes(world['cover'])
            atlas.append(dict(result,ground=base64.b64encode(layers).decode(),trees=world['trees']))
    (ROOT/'settlement.json').write_text(json.dumps(summary,separators=(',',':')))
    template=(ROOT/'settlement_template.html').read_text()
    (ROOT/'settlement.html').write_text(template.replace('__TRIALS__',json.dumps(atlas,separators=(',',':'))))


if __name__=='__main__':
    main(sys.argv[1])
