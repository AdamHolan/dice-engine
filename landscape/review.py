"""C2 exit review. Read-only archives, matched decisions, reversible codecs."""
import hashlib
import json
from pathlib import Path
import sqlite3
import struct
import subprocess
import sys
import zlib

import founding
import glade
import labour
import refine
import subsistence
from founding import ROOT, N, W, PLAN, coords, plan


def require(condition,message):
    if not condition:
        raise ValueError(message)


def archive(name,query,args=()):
    with sqlite3.connect((ROOT/(name+'.sqlite')).as_uri()+'?mode=ro',uri=True) as db:
        return db.execute(query,args).fetchall()


def transpose(data,stride):
    return b''.join(data[k::stride] for k in range(stride))


def measure(data,stride):
    # Test byte planes as a file codec, without changing any native structs.
    planes=zlib.compress(transpose(data,stride),1)
    require(transpose(zlib.decompress(planes),len(data)//stride)==data,'lossy codec')
    return dict(raw=len(data),row=len(zlib.compress(data,1)),planes=len(planes))


def storage(raw,env):
    groups={'region7':measure(raw,20),'environment7':measure(env,12)}
    for rec in subsistence.SURVEYS:
        groups['glade'+str(rec['seed'])]=measure(subsistence.load(rec),20)
        (blob,),=archive('subsistence','SELECT result FROM runs WHERE parent=?',(rec['id'],))
        groups['crop'+str(rec['seed'])]=measure(zlib.decompress(blob),12)
    files={suffix:sum(p.stat().st_size for p in ROOT.glob('*.'+suffix)
                      if not p.stem.endswith('_template')) for suffix in ('html','sqlite')}
    return dict(samples=groups,files=files)


def frozen(key,weather):
    rows=archive('refined','SELECT id,result FROM trials WHERE parent=? AND scenario=?',(key,'mixed'+weather))
    (digest,blob),=rows
    data=zlib.decompress(blob)
    require(hashlib.sha256((key+'mixed'+weather).encode()+data).hexdigest()==digest,'refined hash')
    (old,),=archive('founding','SELECT plans FROM runs WHERE parent=? AND weather=?',
                   (key,'wet' if weather else 'normal'))
    original=zlib.decompress(old)
    require(len(original)==len(data)==N*2*PLAN.size,'plan length')
    view=memoryview(data)
    oldview=memoryview(original)
    grow=same=feasible=changed=0
    for i in range(0,len(data),2*PLAN.size):
        grow+=view[i:i+PLAN.size]==oldview[i:i+PLAN.size]
        if struct.unpack_from('=f',data,i+PLAN.size)[0]:
            feasible+=1
            houses=set(struct.unpack_from('=7i',data,i+PLAN.size+28))
            other=set(struct.unpack_from('=7i',original,i+PLAN.size+28))
            same+=houses==other
            changed+=view[i+PLAN.size+56:i+2*PLAN.size]!=oldview[i+PLAN.size+56:i+2*PLAN.size]
    # Shared grow control plus mixed arms, kept in separate native blocks.
    mixed=b''.join(view[i:i+PLAN.size] for i in range(PLAN.size,len(data),2*PLAN.size))
    require(grow==N,'grow controls diverged')
    return data,dict(grow_identical=grow,feasible=feasible,same_homes=same,
                     different_field_lists=changed,archive=len(blob),mixed_only=len(zlib.compress(mixed,1)))


def batch(binary,raw,env,ids,wet):
    query=struct.pack('='+str(len(ids))+'i',*ids)
    blob=subprocess.check_output([binary,'mixed-wet' if wet else 'mixed','batch'],input=raw+env+query)
    require(len(blob)==len(ids)*2*PLAN.size,'bad sample batch')
    return blob


def evaluate(binary,raw,env,runs):
    cross=refine.approaches(binary,raw,env,'cross')
    dry=refine.approaches(binary,raw,env,'scout')
    rows=refine.search(runs,cross)
    # Restrict the expensive footprint calculation to the old landing window.
    possible=[]
    for s,i in rows:
        if i%W>=239 or refine.distance(i,197*W+239)>6:
            continue
        f=refine.footprint(i,raw,env)
        if f and 4<=f['shore']<=6:
            possible.append((s,i,f,sorted(p[i] for p in dry)[1]))
    cases={}
    for core,area,budget in [(90,75,40),(85,75,40),(95,75,40),(90,70,40),(90,80,40),
                             (90,75,35),(90,75,45),(90,75,30)]:
        # Budgets below 40 tighten the original search. Above 40 only
        # changes the final independent dry-access check.
        sites=[i for s,i,f,d in possible if f['core']>=core and f['usable']>=area and d<=budget*1000]
        cases[f'{core}/{area}/{budget}']=dict(n=len(sites),winner=coords(sites[0]) if sites else None)
    ids=[i for s,i,f,d in possible if f['core']>=90 and f['usable']>=75]
    robust=[j for j,i in enumerate(ids) if sorted(p[i] for p in dry)[1]<=40000]
    require(len(ids)==196 and len(robust)==85 and list(coords(ids[robust[0]]))==glade.PROPOSAL['oak'],
            'baseline mismatch')
    control=[b''.join(data[i*224:i*224+224] for i in ids) for data in runs]
    def assess(results,bonus=11.25):
        scores={}
        changes=[0,0,0,0]
        for j in range(len(ids)):
            valid=True
            score=0
            for original,new in zip(control,results):
                a,b=plan(original,j,1),plan(new,j,1)
                if b[0]==0:
                    valid=False
                    changes[0]+=1
                    continue
                changes[1]+=set(a[7:14])!=set(b[7:14])
                changes[2]+=a[7:14]!=b[7:14]
                changes[3]+=set(a[14:])!=set(b[14:])
                score+=refine.utility(b,bonus)/2
            if valid and j in robust:
                scores[j]=score
        order=sorted(scores,key=scores.get,reverse=True)
        return dict(invalid=changes[0],home_set=changes[1],assignments=changes[2],field_set=changes[3],
                    winner=coords(ids[order[0]]) if order else None,
                    oak_rank=order.index(robust[0])+1 if robust[0] in order else None,
                    top10_overlap=len(set(order[:10]) & set(robust[:10])))
    experiments={}
    for label,columns in [('replay',()),('collection',(8,)),('timber',(4,)),('both',(4,8)),
                          ('friction',(6,11)),('exposure',(3,10)),('fertility',(1,)),
                          ('field',(7,)),('unused',(0,5,9)),('reconstruct',(4,8))]:
        modified=bytearray(env)
        for k in columns:
            if label=='reconstruct':
                modified[k::12]=bytes(round(c*(.35+.0065*m if k==8 else .01*m))
                                     for c,m in zip(raw[17::20],env[2::12]))
            else:
                mean=round(sum(env[k::12])/raw[16::20].count(0))
                modified[k::12]=bytes(0 if water else mean for water in raw[16::20])
        results=[batch(binary,raw,modified,ids,wet) for wet in (False,True)]
        if label in ('replay','unused'):
            require(results==control,label+' differs')
        experiments[label]=assess(results)
    for bonus in (0,7.5,15):
        experiments['water '+str(bonus)]=assess(control,bonus)
    return cases,experiments


def coordination(library):
    fn=labour.engine(library)
    summaries=json.loads((ROOT/'subsistence.json').read_text())
    original=json.loads((ROOT/'labour_results.json').read_text())
    require(original['profile']==labour.PROFILE,'labour input changed')
    result={}
    for meta,reference in zip(summaries,original['maps'],strict=True):
        cells=labour.source(meta)
        groups,slots,_=list(labour.policies(cells,1250))[4]
        trials=[]
        for x in range(10):
            for y in range(10):
                plots=labour.batches(groups,slots,cells,True,(x,y))
                w=labour.calculate(fn,plots,True)
                trials.append(w)
        control=reference['cases'][2][4]['plans']
        require(trials[0]==control[1]['scenarios'][0][0],'shift origin mismatch')
        require(len({w['food'] for w in trials})==1,'moving blocks changed production')
        result[meta['seed']]=dict(separate=control[0]['scenarios'][0][0]['peak'],
            peak=[min(w['peak'] for w in trials),max(w['peak'] for w in trials)],
            total=[min(w['total'] for w in trials),max(w['total'] for w in trials)])
    return result


def main(binary):
    key,raw,env=founding.inputs(7)
    stats=storage(raw,env)
    runs,comparisons=zip(*(frozen(key,w) for w in ('','-wet')))
    cases,ablations=evaluate(binary,raw,env,runs)
    result=dict(habitat=key,storage=stats,coordination=coordination(binary.parent/"labour.so"),comparisons=comparisons,thresholds=cases,trials=ablations)
    payload=json.dumps(result,indent=2)
    (ROOT/'review_results.json').write_text(payload+'\n')
    print('Verified',len(ablations),'matched comparisons and',len(cases),'threshold combinations')


if __name__=='__main__':
    main(Path(sys.argv[1]).resolve())
