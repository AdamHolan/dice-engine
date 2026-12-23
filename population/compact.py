"""E8a. Live memory policies and paired loss of access to communal supper."""
import argparse
import ctypes as c
from statistics import median
from time import perf_counter

from feedback import Byte
from resilience import BUILD, Economy, U, V

WIDTH = dict(matrix=128,A=16,B=16,C=24,D=12,pack2=32,pack3=48,pack4=64)


class Memory(Economy):
    def __init__(self,n,seed,model,days=180,closure=False,build=BUILD,wide=0,local=True):
        if not 1<=days<=255:
            raise ValueError('expected 1..255 days')
        super().__init__(n,seed,'late',1,build,wide)
        self.model,self.days,self.closure = model,days,closure
        self.mode = list(WIDTH).index(model)
        self.pairing = 16 if local else 0
        self.data = (Byte*(n*WIDTH[model]))()
        self.history = (U*(days*n))()
        self.meetings = (Byte*(days*n))()
        self.actions = (Byte*n)()
        self.cohort = (Byte*n)()
        lib = self.p.lib
        lib.closure_cohort.argtypes = [U,U,V]
        lib.closure_cohort.restype = None
        lib.closure_cohort(n,seed,self.cohort)
        self.update = lib.memory_day
        self.update.argtypes = [V,V,U,U,U,U,V,V,V,V]
        self.update.restype = None

    def step(self):
        p = self.p
        if p.day>=self.days:
            raise ValueError('trial complete')
        if self.closure and p.day==self.days//2:
            self.flags |= 32
        offset = p.day*p.n
        row = super().step()
        extra = () if self.visits is None else (self.visits,)
        self.update(p.data,self.t.state,p.n,p.seed,p.day,self.mode|self.pairing,self.actions,
                    c.byref(self.meetings,offset),self.data,c.byref(self.history,4*offset),*extra)
        return row

    def validate(self):
        if self.days!=self.p.day:
            raise ValueError('incomplete history')
        super().validate(self.history)


def audit(t):
    # Replay each person's own eligible encounters using full counts.
    n,days = t.p.n,t.days
    agreement=stored=old=new=eligible=0
    checkpoints = {k:0 for k in (7,30,60) if days//2+k<days}
    for i,current in enumerate(t.p.data[9::16]):
        base = i//128*128
        counts = [0]*129
        winner = 0
        for peer in t.meetings[i::n]:
            if peer:
                counts[peer] += 1
                if counts[peer]>=counts[winner]:
                    winner = peer
        agreement += (current==base+winner-1 if winner else current==t.history[i])
        if not t.cohort[i]:
            continue
        previous = t.history[days//2*n+i]
        first = t.meetings[i:days//2*n:n]
        before = previous-base+1
        if not 1<=before<=128 or before not in first:
            continue
        eligible += 1
        for k in checkpoints:
            then = t.history[(days//2+k)*n+i]
            checkpoints[k] += then-base+1 not in first
        old += previous==current
        new += current-base+1 not in first
        w = WIDTH[t.model]
        if t.mode==0:
            stored += bool(t.data[i*w+before-1])
        elif t.model.startswith('pack'):
            bits=w//16
            value=int.from_bytes(bytes(t.data[i*w:(i+1)*w]),'little')
            stored += bool((value>>((before-1)*bits))&((1<<bits)-1))
        else:
            stored += before in t.data[i*w:(i+1)*w:2]
    early = {f'new_after_{k}':100*v/max(1,eligible) for k,v in checkpoints.items()}
    return dict(**early,agreement=100*agreement/n,old_stored=100*stored/max(1,eligible),
                old_link=100*old/max(1,eligible),new_link=100*new/max(1,eligible))


def compare(n,seed,days,closure,timing,models,local=True):
    result = {}
    for model in models:
        t = Memory(n,seed,model,days,closure,local=local)
        start = perf_counter()
        rows = [t.step() for _ in range(days)]
        ms = 1000*(perf_counter()-start)/days
        t.validate()
        p = t.p
        week = t.history[(days-7)*n:(days-6)*n]
        retained = sum(a==b for a,b in zip(week,p.data[9::16]))
        topics = [p.data[12::16]]+[p.news[k::10] for k in range(0,10,2)]
        cash = p.data[6::16]
        if not t.mode:
            ref,balances = topics,cash
        diff = sum(bool(a)!=bool(b) for x,y in zip(ref,topics) for a,b in zip(x,y))
        prior_week = sum(a==b for a,b in zip(t.history[(days-1)*n:days*n],
                         t.history[(days-8)*n:(days-7)*n])) if days>=8 else 0
        row = dict(ms=ms,prior_week=100*prior_week/n,week=100*retained/n,news_diff=100*diff/(6*n),
                   reach=100*sum(bool(x) for topic in topics for x in topic)/(6*n),
                   cash_diff=100*sum(a!=b for a,b in zip(cash,balances))/n,
                   short=100*p.summary()['short_person_days']/n,fees=t.fees/n,
                   finished=100*sum(d['finish'] for d in rows)/(days*n))
        if not timing:
            row.update(audit(t))
        result[model] = row
        del t,p
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=5000)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument('--days',type=int,default=180)
    parser.add_argument('--timing',action='store_true')
    parser.add_argument("--packed-only",action="store_true")
    parser.add_argument("--linear",action="store_true")
    args = parser.parse_args()
    if not 8<=args.days<=255:
        parser.error('expected 8..255 days')
    models = [m for m in WIDTH if not args.packed_only or m=="matrix" or m.startswith("pack")]
    for closure in ([False] if args.timing else [False,True]):
        runs = [compare(args.n,s,args.days,closure,args.timing,models,not args.linear) for s in args.seeds]
        for m in models:
            print('closure' if closure else 'normal',m,
                  {k:round(median(r[m][k] for r in runs),4) for k in runs[0][m]},flush=True)
