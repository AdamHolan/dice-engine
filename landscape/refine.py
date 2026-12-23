"""C2b.3b, seed 7. Founding search first, separate author review second."""
from founding import (IDS, ROOT, N, W, POINTS, inputs, run, plan, coords,
                      hashlib, sqlite3, sys, zlib, subprocess, json)
from math import hypot

STARTS = (20,25,30)
RIVERBANK = 204*W+195


def distance(a,b):
    return hypot(a%W-b%W,a//W-b//W)/8


def approaches(binary,raw,env,mode):
    return [memoryview(subprocess.check_output([binary,mode,str(x*8)],input=raw+env)).cast('i')
            for x in STARTS]


def utility(p,water_bonus):
    return round(p[0]-(15-water_bonus)*(1-p[5]/2200),3)


def search(runs,paths):
    # Compare only feasible plans across both conditions. Blend partial water
    # relief with ordinary carrying. Preserve the requirement for a bank.
    rows=[]
    for i in range(N):
        if sum(p[i]<=40000 for p in paths)<2:
            continue
        normal,wet=(plan(data,i,1) for data in runs)
        if not normal[0] or not wet[0]:
            continue
        score=sum(utility(p,b) for p in (normal,wet) for b in (15,7.5))/4
        rows.append((score,i))
    return sorted(rows,reverse=True)


def footprint(i,raw,env):
    x,y=i%W,i//W
    if min(x,y,W-1-x,W-1-y)<48:
        return None
    dry=gentle=core=0
    shore=999
    for dy in range(-48,49):
        for dx in range(-48,49):
            r=dx*dx+dy*dy
            if r>48**2:
                continue
            j=i+dx+dy*W
            water=raw[j*20+16]
            if water==4 and dx>0:
                shore=min(shore,r**.5/8)
            if water:
                continue
            dry+=1
            if raw[j*20+19]<=25 and env[j*12+10]<50:
                gentle+=1
                core+=r<=64
    return dict(dry=round(dry*100/7213,1),usable=round(gentle*100/7213,1),
                core=round(core*100/197,1),shore=round(shore,2))


def load(binary):
    key,raw,env=inputs(7)
    paths=approaches(binary,raw,env,'cross')
    dry=approaches(binary,raw,env,'scout')
    runs=[]
    with sqlite3.connect(ROOT/'refined.sqlite') as db:
        db.execute('CREATE TABLE IF NOT EXISTS trials(id TEXT PRIMARY KEY, parent TEXT, scenario TEXT, result BLOB)')
        for scenario in ('mixed','mixed-wet'):
            data=run(binary,raw,env,scenario)
            digest=hashlib.sha256((key+scenario).encode()+data).hexdigest()
            db.execute('INSERT OR IGNORE INTO trials VALUES(?,?,?,?)',
                       (digest,key,scenario,zlib.compress(data,1)))
            saved,=db.execute('SELECT result FROM trials WHERE id=?',(digest,)).fetchone()
            if zlib.decompress(saved)!=data:
                raise ValueError('snapshot mismatch')
            runs.append(data)
    return raw,env,paths,dry,runs


def screen(rows,raw,env):
    # Existing ferry landing, near the western tip of Sweetwater. A direct
    # radius tests footprint overlap only, not a pedestrian route.
    landing=197*W+239
    for s,i in rows:
        if distance(i,landing)>6 or i%W>=239:
            continue
        f=footprint(i,raw,env)
        if f and 4<=f['shore']<=6 and f['core']>=90 and f['usable']>=75:
            yield s,i,f


def publish(raw,env,paths,dry,runs):
    from founding import encode, pack_plans
    rows=search(runs,paths)
    screened=list(screen(rows,raw,env))
    finalists=[]
    for score,i,f in screened:
        if all(distance(i,j)>=1.5 for j in finalists):
            finalists.append(i)
            if len(finalists)==3:
                break
    if len(finalists)!=3:
        raise ValueError('review candidate spacing')
    def retained(i):
        a,b=(plan(data,i,1) for data in runs)
        return len(set(a[7:14]) & set(b[7:14]))
    # Prefer the strongest screened site still accessible without inferred fords.
    robust=[i for _,i,_ in screened if sum(p[i]<=40000 for p in dry)>=2]
    if not robust:
        raise ValueError('no independently reachable city candidate')
    pick=robust[0]
    print('No-crossing survivors',len(robust))
    points={'Recommended':pick}
    for i in finalists:
        if i!=pick:
            points['Alternative '+str(len(points))]=i
    points.update(POINTS)
    points['Old bank']=RIVERBANK
    points['Scout best']=rows[0][1]
    review={}
    scores={i:s for s,i in rows}
    print('Scouted and feasible',len(rows),'screened',len(screened))
    for name,i in points.items():
        f=footprint(i,raw,env)
        if f:
            review[i]=dict(f,retained=retained(i),dry_routes=sum(p[i]<=40000 for p in dry))
        print(name,coords(i),scores.get(i),review.get(i))
        print(' approaches', [p[i] for p in paths],'dry only',[p[i] for p in dry])
    maps=[]
    for data in runs:
        for bonus in (15,7.5):
            values=[0]*N
            for _,i in rows:
                values[i]=utility(plan(data,i,1),bonus)
            maps.append(dict(count=len(rows),packed=pack_plans(data,1,raw,env,values)))
    payload=dict(points=points,pick=pick,review=review,maps=maps,
                 land=encode(raw[16::20]+raw[17::20]+env[7::12]))
    html=(ROOT/'founding_template.html').read_text().replace('__SURVEY__',json.dumps(payload))
    (ROOT/'refined.html').write_text(html)
    # Keep the normal layout available to the next experiment as a proposal.
    record=dict(seed=7,terrain=IDS[7],status='working candidate',oak=coords(pick),
                review=review[pick],alternatives=[coords(i) for i in finalists if i!=pick])
    for scenario,data in zip(('ordinary','wet'),runs):
        p=plan(data,pick,1)
        record[scenario]=dict(shore=coords(p[4]),water_effort=p[5],adapted=p[6],
                              homes=list(map(coords,p[7:14])),fields=list(map(coords,p[14:])))
    (ROOT/'founders.json').write_text(json.dumps(record,indent=2)+'\n')


if __name__=='__main__':
    publish(*load(sys.argv[1]))
