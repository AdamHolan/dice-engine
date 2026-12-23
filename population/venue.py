"""Stable venue experiment on live C8 household, news and activity days."""
import ctypes as c
import json
import sys
from pathlib import Path
from random import Random
from hashlib import sha256
from collections import Counter
import lasting
from merge_audit import setup,ROOT
from resilience import Economy

V,I=c.c_void_p,c.c_int
SIZE=85

class Archive:
    def __init__(self,build,keys):
        self.n=len(keys)
        self.lib=lib=c.CDLL(str(build/'venue.so'))
        for name,ret,args in [('new',V,[I,V]),('free',None,[V]),('step',I,[V,I,V,V,V]),
                              ('save',I,[V,I,V]),('load',I,[V,I,V,I])]:
            fn=getattr(lib,'venue_'+name)
            fn.restype,fn.argtypes=ret,args
        self.ptr=lib.venue_new(self.n,(c.c_uint32*self.n)(*keys))
        if not self.ptr:
            raise ValueError('storage keys')
        self.out=(I*self.n)()

    def close(self):
        if self.ptr:
            self.lib.venue_free(self.ptr)
            self.ptr=None

    def step(self,day,peers,moves):
        if len(peers)!=self.n or (moves is not None and len(moves)!=self.n):
            raise ValueError('roster')
        slots=None if moves is None else (c.c_uint16*self.n)(*moves)
        if not self.lib.venue_step(self.ptr,day,(I*self.n)(*peers),slots,self.out):
            raise ValueError('peer')
        return list(self.out)

    def save(self):
        buf=(c.c_uint8*(6+7*self.n))()
        return [bytes(buf[:self.lib.venue_save(self.ptr,i,buf)]) for i in range(self.n)]

    def load(self,rows):
        if len(rows)!=self.n or not all(self.lib.venue_load(self.ptr,i,b,len(b)) for i,b in enumerate(rows)):
            raise ValueError('memory checkpoint')

def group(ids,towns,labels,homes,excluded,day,mode,seed=70000):
    # Same random priority per resident in every control, even if the
    # group changes size or arrives in a different enumeration order.
    order=sorted(ids)
    Random(seed+day).shuffle(order)
    pending={}
    peers=[-1]*len(order)
    for i in order:
        if not labels[i]:
            continue
        key=(None if mode=='block' else towns[i],labels[i],
             None if mode=='stable' else i//128)
        j=pending.pop(key,None)
        if j is None:
            pending[key]=i
        elif homes[i]!=homes[j]:
            if j not in excluded[i]:
                peers[i]=j
            if i not in excluded[j]:
                peers[j]=i
    return peers

def arrays(t):
    return [x for x in (t.p.data,t.p.news,t.p.groups,t.p.sources,t.accounts,t.t.state,t.history) if x is not None]

def run(build,mode='stable',shuffle=False,resume=False,n=1020,days=240,cap=False,attendance=None,seed=70000,freeze=None):
    if n%170 or n>2048 or n<170 or mode not in ('stable','block','scoped'):
        raise ValueError('fixture')
    ids=list(range(n))
    keys=ids.copy()
    if shuffle:
        Random(735).shuffle(ids)
        Random(736).shuffle(keys)
    t=setup(n,days,build,packed=True)
    homes=t.p.data[::16]
    excluded=[t.p.data[16*i+10:16*i+12] for i in range(n)]
    fallback=t.p.data[9::16]
    towns=[i//SIZE for i in range(n)]
    movers=set(Random(733).sample(sorted(set(homes[:SIZE])),3))
    away=[towns[i] ^ int(homes[i%SIZE] in movers) for i in range(n)]
    ref=lasting.Memory(n,'three')
    queues=[{} for _ in ids]
    mem=Archive(build,keys)
    stats=Counter(wrong=0,cross=0,events=0,recognised=0,decisive=0)
    trace=sha256()
    try:
        for day in range(1,days+1):
            p=t.p
            t.history[(day-1)*n:day*n]=p.data[9::16]
            Economy.step(t)
            actions=t.t.state[4::10]
            labels=[t.visits[15*i+3*a-1] if a else 0 for i,a in enumerate(actions)]
            current=away if 80<day<=160 else towns
            moves=None
            if day in (81,161):
                moves=[128*x for x in current]
                ref.move(moves)
            if attendance is not None:
                attendance.choose(day,current,labels)
            peers=group(ids,current,labels,homes,excluded,day,mode,seed)
            if attendance is not None:
                attendance.observe(day,current,labels,peers)
            best=mem.step(day,peers,moves)
            for i,j in enumerate(peers):
                if j>=0:
                    assert labels[i] and labels[i]==labels[j] and homes[i]!=homes[j] and j not in excluded[i]
                    stats['events']+=1
                    stats['wrong']+=current[i]!=current[j]
                    stats['cross']+=i//128!=j//128
                if cap and (day+i)%60==0:
                    for k,v in ref.score[i].items():
                        if v==1 and k in ref.known[i]:
                            queues[i][k]=None
                    stats['peak_dormant']=max(stats['peak_dormant'],len(queues[i]))
                    if len(queues[i])>32:
                        raise AssertionError('cap reached, separate replay required')
                result=ref.update(day,i,j)
                if cap:
                    queues[i].pop(j,None)
                if result:
                    stats['recognised']+=result[1] and not result[0]
                    stats['decisive']+=result[3]
                if best[i]!=ref.best[i]:
                    raise AssertionError((day,i,best[i],ref.best[i]))
                p.data[16*i+9]=best[i] if best[i]>=0 else fallback[i]
            if attendance is not None:
                attendance.best=best
            trace.update(bytes(actions))
            trace.update(bytes((I*n)(*peers)))
            if resume and day==days//2:
                rows=mem.save()
                mem.close()
                mem=Archive(build,keys)
                mem.load(rows)
                fresh=setup(n,days,build,packed=True)
                for dest,src in zip(arrays(fresh),arrays(t),strict=True):
                    c.memmove(dest,src,c.sizeof(src))
                fresh.p.day,fresh.fees,fresh.assigned=day,t.fees,t.assigned
                t=fresh
        t.validate()
        if freeze is not None:
            freeze(t.p,ref)
        for a in arrays(t):
            trace.update(bytes(a))
        behaviour=trace.hexdigest()
        rows=mem.save()
        for row in rows:
            trace.update(row)
        dormant=[len(k-r.keys()) for k,r in zip(ref.known,ref.score)]
        active=sum(map(len,ref.score))
        payload=sum(map(len,rows))
        pages=payload-6*n-3*active
        reports=[bool(x) for x in t.p.data[12::16]]+list(map(bool,t.p.news[::2]))
        return dict(stats,n=n,days=days,active=active,dormant=sum(dormant),max_dormant=max(dormant),
                    pages=pages,row_bytes=payload,flat_rows=payload-pages+3*sum(dormant),
                    reached=sum(reports),behaviour=behaviour,digest=trace.hexdigest()),reports,list(t.history)
    finally:
        mem.close()

def experiment(build):
    results={}
    for name in ('stable','block','scoped','shuffled','reload'):
        row,reports,links=run(build,name if name in ('block','scoped') else 'stable',
                              shuffle=name=='shuffled',resume=name=='reload',cap=True)
        if name=='stable':
            base,history=reports,links
        row['changed_reach']=sum(x!=y for x,y in zip(base,reports))
        row['changed_routes']=sum(x!=y for x,y in zip(history,links))
        print(name,row,flush=True)
        results[name]=row
    assert results['stable']['behaviour']==results['shuffled']['behaviour']
    assert results['stable']['wrong']==results['scoped']['wrong']==0
    assert results['stable']['cross']>0 and results['block']['wrong']>0
    assert results['stable']==results['reload']
    assert results['shuffled']['changed_routes']==results['shuffled']['changed_reach']==0
    (ROOT/'venue.json').write_text(json.dumps(results,indent=2)+'\n')

if __name__=='__main__':
    experiment(Path(sys.argv[1]))
