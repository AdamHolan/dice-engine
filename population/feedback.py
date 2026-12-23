"""E7d. Run the E7b economy and E7c contacts in chronological order."""
import argparse
import ctypes as c
from statistics import median
from time import perf_counter

from resilience import Economy, BUILD, U, V

MODES = dict(fixed=0,recent=1,familiar=3)
Byte = c.c_uint8


class Feedback(Economy):
    def __init__(self,n,seed,mode,held=1,days=32,response=True,build=BUILD,wide=0,stable=True,local=True):
        if not 1<=days<=255:
            raise ValueError('expected 1..255 days')
        super().__init__(n,seed,'late' if response else 'security',held,build,wide)
        self.mode = MODES[mode]
        self.order = (16 if local else 8) if stable and self.mode else 0
        self.days = days
        self.actions = (Byte*(days*n))()
        self.prior = (Byte*n)()
        self.counts = (Byte*(128*n))() if self.mode==3 else None
        self.history = (U*(days*n))() if self.mode else None
        self.update = self.p.lib.feedback_links
        self.update.argtypes = [V,V,U,U,U,U,V,V,V,V]
        self.update.restype = None

    def step(self):
        p = self.p
        if p.day>=self.days:
            raise ValueError('trial complete')
        offset = p.day*p.n
        row = super().step()
        snapshot = c.byref(self.history,4*offset) if self.mode else None
        self.update(p.data,self.t.state,p.n,p.seed,p.day,self.mode|self.order,
                    c.byref(self.actions,offset),self.prior,self.counts,snapshot)
        return row

    def validate(self):
        if self.days!=self.p.day:
            raise ValueError('incomplete history')
        super().validate(self.history)


def run(n,seed,mode,held,days,response,stable=True,local=True):
    t = Feedback(n,seed,mode,held,days,response,stable=stable,local=local)
    start = perf_counter()
    rows = [t.step() for _ in range(days)]
    ms = 1000*(perf_counter()-start)/days
    t.validate()
    p = t.p
    reports = [p.data[12::16]]+[p.news[k::10] for k in range(0,10,2)]
    result = dict(ms=ms,short=100*p.summary()['short_person_days']/n,
                  fees=t.fees/n,finish=100*sum(d['finish'] for d in rows)/(n*days),
                  reach=100*sum(bool(x) for topic in reports for x in topic)/(6*n))
    links = p.data[9::16]
    if t.mode and days>=8:
        result['week_retained'] = 100*sum(a==b for a,b in zip(
            links,t.history[(days-7)*n:(days-6)*n]))/n
    return result,reports,t.actions,links,p.data[6::16]


def compare(n,seed,held,days,response,stable=True,local=True):
    results = {}
    for mode in MODES:
        row,reports,actions,links,cash = run(n,seed,mode,held,days,response,stable=stable,local=local)
        if mode=='fixed':
            base,reference,balances = reports,actions,cash
        else:
            # Only reports received before settlement can change spending.
            row['warning_diff'] = 100*sum((0<a<10)!=(0<b<10)
                                          for a,b in zip(reports[0],base[0]))/n
            row['news_diff'] = 100*sum(bool(a)!=bool(b) for x,y in zip(reports,base)
                                       for a,b in zip(x,y))/(6*n)
            row['cash_diff'] = 100*sum(a!=b for a,b in zip(cash,balances))/n
            for day in (9,14,32,days):
                if day<=days:
                    start = (day-1)*n
                    row[f'action_{day}'] = 100*sum(a!=b for a,b in zip(
                        actions[start:start+n],reference[start:start+n]))/n
            if not response:
                assert bytes(actions)==bytes(reference) and cash==balances
        results[mode] = row
    return results


def paired(n,seed,held,days,stable=True,local=True):
    """Hold each network rule fixed and toggle only the response to news."""
    result = {}
    for mode in MODES:
        a,x,u,p,cash = run(n,seed,mode,held,days,True,stable,local)
        b,y,v,q,other = run(n,seed,mode,held,days,False,stable,local)
        result[mode] = dict(links=100*sum(i!=j for i,j in zip(p,q))/n,
                            actions=100*sum(i!=j for i,j in zip(u[-n:],v[-n:]))/n,
                            cash=100*sum(i!=j for i,j in zip(cash,other))/n,
                            audience=100*sum(bool(i)!=bool(j) for left,right in zip(x,y)
                                             for i,j in zip(left,right))/(6*n))
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=10000)
    parser.add_argument('--days',type=int,default=32)
    parser.add_argument('--held',type=int,choices=(1,3),default=1)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    experiment = parser.add_mutually_exclusive_group()
    experiment.add_argument('--ignore-news',action='store_true')
    experiment.add_argument('--paired',action='store_true')
    parser.add_argument("--attendance-order",action="store_true")
    parser.add_argument("--linear",action="store_true")
    args = parser.parse_args()
    runs = []
    for seed in args.seeds:
        config = (args.n,seed,args.held,args.days)
        stable = not args.attendance_order
        runs.append(paired(*config,stable,not args.linear) if args.paired else
                    compare(*config,not args.ignore_news,stable,not args.linear))
    for mode in MODES:
        print(mode,{k:round(median(r[mode][k] for r in runs),5) for k in runs[0][mode]},flush=True)
