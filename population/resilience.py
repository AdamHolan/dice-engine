"""E7b. Compare linked economic policies on the same disposable population."""
import argparse
import ctypes as c
from statistics import median
from time import perf_counter

from integrated import BUILD, Integrated, Stats, U, V, FIELDS
from pilot import Journal

EXACT, RECYCLE, TIME, SECURITY, NEWS = 1,2,4,8,16
ALL = EXACT|RECYCLE|TIME|SECURITY
CASES = {'reserve':(0,0), 'expenses':(EXACT,0), 'circulation':(EXACT|RECYCLE,0),
         'shifts':(EXACT|RECYCLE|TIME,0), 'security':(ALL,0),
         'late':(ALL|NEWS,0), 'one':(ALL|NEWS,1), 'three':(ALL|NEWS,3)}
KEYS = FIELDS+['fees','notices','assigned','stress','short']


class Economy:
    def __init__(self,n,seed,case,held=1,build=BUILD,wide=0):
        self.flags,self.lead = CASES[case]
        base = Integrated(n,seed,'reserve',held,build,wide)
        self.p,self.t = base.p,base.t
        self.accounts = (U*(4*n))()
        self.visits = None
        self.members = None
        self.fees = 0
        self.assigned = 0
        lib = self.p.lib
        for name,args in [('account_day',[V,V,U,U,U,U]),
                          ('account_projects',[V,V,V,U,U,V,U,U,U,U,V,V]),
                          ('validate_accounts',[V,U,U,U,U,U,V])]:
            fn = getattr(lib,name)
            fn.argtypes = args
            fn.restype = c.c_int if name=='validate_accounts' else None

    def bind_households(self, pairs):
        """Bind (resident ID, home ID) rows once, independent of input order."""
        p = self.p
        rows = sorted(pairs)
        if p.day or [i for i,h in rows]!=list(range(p.n)) or any(
                type(i)!=int or type(h)!=int or not 0<h<2**32 for i,h in rows):
            raise ValueError('invalid membership or trial already started')
        homes = {}
        stride = p.size//4
        for i,h in rows:
            homes.setdefault(h,[]).append(i)
            p.data[i*stride] = h
        for group in homes.values():
            for k,i in enumerate(group):
                p.data[i*stride+8] = group[(k+1)%len(group)] if len(group)>1 else (i+1)%p.n
        if not p.lib.localize(p.data,p.n,p.seed):
            raise MemoryError('contact binding failed')
        self.members = (U*p.n)(*(i for h in sorted(homes) for i in homes[h]))
        p.lib.household_day.argtypes = [V,V,U,U,U,U,V]
        p.lib.household_validate.argtypes = [V,U,U,U,U,U,V,V,V]

    def step(self):
        p,t = self.p,self.t
        if p.day>=100000:
            raise ValueError('day out of range')
        p.day += 1
        args = (p.data,self.accounts,p.n,p.day,p.affected,p.pooled)
        if self.members is None:
            p.lib.account_day(*args)
        elif not p.lib.household_day(*args,self.members):
            p.day -= 1
            raise ValueError('invalid household index')
        p.lib.social(p.data,p.n,p.day,p.seed,p.rules,Journal(),p.news,p.mode,
                     p.groups,p.community,p.sources)
        stats = (Stats*len(KEYS))()
        p.lib.account_projects(p.data,t.state,self.accounts,p.n,p.seed,t.menu,p.day,
                               p.affected,self.flags,self.lead,stats,self.visits)
        row = dict(zip(KEYS,stats))
        self.fees += row['fees']
        self.assigned += row['assigned']
        return row

    def validate(self,history=None,*,external=None):
        p = self.p
        ledger,news = p.lib.validate_accounts,p.lib.validate_news
        extra = ()
        if history is not None:
            if not isinstance(history,U*(p.n*p.day)):
                raise ValueError('invalid link history')
            ledger,news = p.lib.validate_accounts_at,p.lib.validate_news_at
            ledger.argtypes = p.lib.validate_accounts.argtypes+[V]
            news.argtypes = p.lib.validate_news.argtypes+[V]
            extra = (history,)
        if self.members is not None:
            ledger = p.lib.household_validate
            ledger_extra = (history,self.members)
        else:
            ledger_extra = extra
        if external is not None:
            if self.members is None or not isinstance(external,c.c_int32*p.n):
                raise ValueError('expected one signed flow per household member')
            ledger = p.lib.household_validate_flow
            ledger.argtypes = p.lib.household_validate.argtypes+[V]
            ledger_extra += (external,)
        if not ledger(p.data,p.n,p.day,p.seed,p.affected,p.pooled,self.accounts,*ledger_extra):
            raise ValueError('unbalanced ledger')
        if not news(p.data,p.news,p.n,p.seed,p.day,p.mode,p.groups,p.community,*extra):
            raise ValueError('invalid news')
        if sum(self.accounts[::4]) != (self.fees if self.flags & RECYCLE else 0):
            raise ValueError('unmatched service fees')
        if sum(self.accounts[1::4])+sum(v&255 for v in self.accounts[3::4])!=self.assigned:
            raise ValueError('unmatched shifts')


def run(n,seed,case,held,days):
    t = Economy(n,seed,case,held)
    start = perf_counter()
    rows = [t.step() for _ in range(days)]
    ms = 1000*(perf_counter()-start)/days
    t.validate()
    s = {k:sum(r[k] for r in rows) for k in KEYS}
    assert s['short']==t.p.summary()['short_person_days']
    assert s['start']==s['finish']+s['quit']+s['forced']+rows[-1]['active']
    # Packed layout. Split by household wage as in E7. Receipts are gross.
    wage,shorts = t.p.data[2::16],t.p.data[7::16]
    low = [i for first in range(0,n,4)
           if sum(wage[first:first+4]) < 11*min(4,n-first)
           for i in range(first,min(first+4,n))]
    low_short = sum(shorts[i] for i in low)
    receipts = sorted(t.accounts[::4],reverse=True)
    return dict(low=100*low_short/max(1,len(low)),
                high=100*(s['short']-low_short)/max(1,n-len(low)),
                top_share=100*sum(receipts[:n//10])/max(1,sum(receipts)),
                short=100*s['short']/n,early=100*sum(r['short'] for r in rows[6:9])/n,
                fees=s['fees']/n,missed=100*sum(t.accounts[1::4])/n,
                finish=100*s['finish']/(n*days),gap=s['gap']/(n*days),ms=ms)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=10000)
    parser.add_argument('--days',type=int,default=180)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument('--held',type=int,choices=[1,3],default=1)
    parser.add_argument('--cases',choices=CASES,nargs='+',default=list(CASES))
    args = parser.parse_args()
    if not 1<=args.days<=100000:
        parser.error('invalid days')
    for case in args.cases:
        rows = [run(args.n,seed,case,args.held,args.days) for seed in args.seeds]
        print(case,{k:round(median(d[k] for d in rows),5) for k in rows[0]},flush=True)
