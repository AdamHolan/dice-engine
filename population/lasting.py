"""C8 mobility trial. Python reference simulation and packed checkpoint experiment."""
from collections import defaultdict
from pathlib import Path
from random import Random
import json
import sys

import merge_audit as audit

ROOT=Path(__file__).resolve().parent
BLOCK=128
DAYS=1800
POLICIES=('global60','local60','two','three','four')
THRESHOLD=dict(two=2,three=3,four=4)
MASK=(1<<20)-1


def slots(n,movers,away):
    # Symmetric migration exchanges the same household slots in paired towns.
    return [i^BLOCK if away and i in movers else i for i in range(n)]


def meetings(ids,locations,labels,homes,excluded,day):
    tables=defaultdict(list)
    for i in ids:
        if labels[i]:
            tables[locations[i]//BLOCK,labels[i]].append(i)
    result=[-1]*len(ids)
    for (town,venue),group in tables.items():
        group.sort()
        Random((day<<32)+(town<<16)+venue).shuffle(group)
        for a,b in zip(group[::2],group[1::2]):
            if homes[a]!=homes[b]:
                if b not in excluded[a]:
                    result[a]=b
                if a not in excluded[b]:
                    result[b]=a
    return result


def generate(build,blocks=16,reverse=False,days=DAYS):
    if blocks%2 or not 2<=blocks<=MASK//BLOCK:
        raise ValueError('need paired towns')
    n=BLOCK*blocks
    t=audit.setup(n,180,build)
    homes=t.p.data[::16]
    excluded=[t.p.data[16*i+10:16*i+12] for i in range(n)]
    # Replay the activity schedule twice, varying the encounter shuffle.
    schedule=[]
    for _ in range(180):
        t.step()
        schedule.append(bytes(t.visits[15*i+3*a-1] if a else 0 for i,a in enumerate(t.actions)))
    t.validate()
    movers=set()
    for b in range(0,blocks,2):
        first=b*BLOCK
        chosen=Random(733+b).sample(sorted(set(homes[first:first+BLOCK])),3)
        for i in range(first,first+BLOCK):
            if homes[i] in chosen:
                movers.update((i,i+BLOCK))
    ids=list(range(n))
    if reverse:
        ids.reverse()
    home,away=[slots(n,movers,flag) for flag in (False,True)]
    streams=[]
    for day in range(1,days+1):
        loc=away if 120<day<=240 else home
        streams.append(meetings(ids,loc,schedule[(day-1)%180],homes,excluded,day))
    return movers,streams


class Memory:
    """Positive scores are active, durable zeroes remain recognisable."""
    def __init__(self,n,policy):
        self.policy=policy
        self.score=[{} for _ in range(n)]
        self.known=[set() for _ in range(n)]
        self.best=[-1]*n

    def move(self,loc):
        if self.policy=='global60':
            return
        for i,row in enumerate(self.score):
            for j in list(row):
                if loc[i]//BLOCK!=loc[j]//BLOCK and j not in self.known[i]:
                    del row[j]
            if self.best[i] not in row:
                self.best[i]=max(row,key=lambda j:(row[j],-j),default=-1)

    def update(self,day,i,peer):
        row,known=self.score[i],self.known[i]
        if (day+i)%60==0:
            for j in list(row):
                if row[j]==1:
                    del row[j]
                else:
                    row[j]-=1
            if self.best[i] not in row:
                self.best[i]=-1
        if peer<0:
            return None
        old=row.get(peer,0)
        recognised=peer in known
        # Recognition gives one extra point only if short-term strength expired.
        value=min(15,old+1+int(recognised and not old))
        threshold=THRESHOLD.get(self.policy)
        if threshold and value>=threshold:
            known.add(peer)
        incumbent=self.best[i]
        rival=row.get(incumbent,0)
        if value>=rival:
            self.best[i]=peer
        row[peer]=value
        return (bool(old),recognised,incumbent!=peer and 1<rival<=value,
                incumbent!=peer and old+1<rival<=value)


def packing(policy):
    radix=THRESHOLD[policy]
    digits={2:8,3:5,4:4}[radix]
    return radix,digits,(BLOCK+digits-1)//digits


def encode(m,loc):
    # 20-bit stable resident IDs, 4-bit strength. Current slot directory
    # accounts for one 3-byte global ID per position. Local strengths range from
    # zero through threshold minus one, packed as base 2, 3 or 4 digits.
    n=len(loc)
    if m.policy not in THRESHOLD or n>MASK or sorted(loc)!=list(range(n)):
        raise ValueError('invalid split checkpoint')
    directory=bytearray(3*n)
    radix,digits,width=packing(m.policy)
    local=bytearray(width*n)
    durable=bytearray()
    offsets=bytearray(4)
    for i,row in enumerate(m.score):
        directory[3*loc[i]:3*loc[i]+3]=i.to_bytes(3,'little')
        for j,v in row.items():
            if j in m.known[i]:
                continue
            if loc[i]//BLOCK!=loc[j]//BLOCK or not 0<v<THRESHOLD[m.policy]:
                raise ValueError('invalid local identity or strength')
            pos=loc[j]%BLOCK
            local[width*i+pos//digits]+=v*radix**(pos%digits)
        for j in sorted(m.known[i]):
            durable.extend((j|(row.get(j,0)<<20)).to_bytes(3,'little'))
        offsets.extend((len(durable)//3).to_bytes(4,'little'))
    return tuple(map(bytes,(directory,local,offsets,durable)))


def reload(policy,packed,best):
    # Active routing ID is already in the resident, outside this payload.
    directory,local,offsets,durable=packed
    radix,digits,width=packing(policy)
    n=len(best)
    ids=[int.from_bytes(directory[i:i+3],'little') for i in range(0,len(directory),3)]
    loc=[0]*n
    for slot,i in enumerate(ids):
        loc[i]=slot
    m=Memory(n,policy)
    m.best=best.copy()
    for i in range(n):
        base=loc[i]//BLOCK*BLOCK
        for pos in range(BLOCK):
            v=local[i*width+pos//digits]//radix**(pos%digits)%radix
            if v:
                m.score[i][ids[base+pos]]=v
        start,end=[int.from_bytes(offsets[4*j:4*j+4],'little') for j in (i,i+1)]
        for k in range(start,end):
            word=int.from_bytes(durable[3*k:3*k+3],'little')
            j,v=word&MASK,word>>20
            m.known[i].add(j)
            if v:
                m.score[i][j]=v
    return m,loc


def experiment(movers,streams,policy):
    n=len(streams[0])
    m=Memory(n,policy)
    loc=list(range(n))
    seen=[set() for _ in range(n)]
    reunited=[set() for _ in range(n)]
    results=[]
    totals=[0]*4
    example=None
    for day,events in enumerate(streams,1):
        if day in (121,241):
            loc=slots(n,movers,day==121)
            m.move(loc)
        for i,j in enumerate(events):
            metrics=m.update(day,i,j)
            if j<0:
                continue
            if day<=120:
                if (i in movers)!=(j in movers):
                    seen[i].add(j)
            elif 240<day<=360 and j in seen[i] and j not in reunited[i]:
                reunited[i].add(j)
                if metrics[3] and example is None:
                    example=dict(resident=i,peer=j,day=day,
                                 encounters=[k for k,row in enumerate(streams[:day],1) if row[i]==j])
                for k,value in enumerate(metrics):
                    totals[k]+=value
        if day in (120,240,360,720,1080,1440,1800):
            lengths=sorted(map(len,m.known))
            snapshot=dict(day=day,lasting=sum(lengths),p95=lengths[(95*n-1)//100],
                          dormant=sum(j not in m.score[i] for i,row in enumerate(m.known) for j in row),
                          active=sum(map(len,m.score)),
                          separated=sum(j in m.score[i] or j in m.known[i] for i,row in enumerate(seen) for j in row))
            if policy in THRESHOLD:
                packed=encode(m,loc)
                snapshot['bytes']=sum(map(len,packed))
                restored,where=reload(policy,packed,m.best)
                if vars(m)!=vars(restored) or loc!=where:
                    raise ValueError('memory round trip failed')
                m=restored
            results.append(snapshot)
    return dict(snapshots=results,example=example,opportunities=sum(map(len,seen)),reunions=sum(map(len,reunited)),
                active_before=totals[0],recognised=totals[1],history_decided=totals[2],bonus_decided=totals[3])


def run(build):
    movers,streams=generate(build)
    result=dict(n=len(streams[0]),movers=len(movers),cases={})
    for policy in POLICIES:
        result['cases'][policy]=experiment(movers,streams,policy)
    return result


if __name__=='__main__':
    result=run(Path(sys.argv[1]) if len(sys.argv)>1 else audit.f.BUILD)
    print(result)
    (ROOT/'lasting.json').write_text(json.dumps(result,indent=2)+'\n')
    template=(ROOT/'lasting_template.html').read_text()
    (ROOT/'lasting.html').write_text(template.replace('__DATA__',json.dumps(result)))
