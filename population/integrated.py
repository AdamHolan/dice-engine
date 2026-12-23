"""E7. Disposable economic, communication and project trials."""
import argparse
import ctypes as c
from statistics import median
from time import perf_counter

from preferences import BUILD, NEWS, TOPICS, Experiment, Stats, U, V, action
from projects import Projects, FIELDS

MODES = ('separate','cash','reserve','warning')


class Integrated:
    def __init__(self,n,seed,mode,held,build=BUILD,wide=0):
        self.mode = MODES.index(mode)
        e = Experiment(n,seed,build,wide,news=True)
        self.p = e.pop
        e.lib.project_interests(e.pop.data,n,b''.join(action(NEWS[t]) for t in TOPICS))
        self.t = Projects(e,'forecast',held=held)
        self.fn = e.lib.ledger_projects
        self.fn.argtypes = [V,V,U,U,V,U,U,V]
        self.fn.restype = None

    def step(self):
        p,t = self.p,self.t
        economy,news,_ = p.advance(1)[0]
        start = perf_counter()
        if self.mode:
            stats = (Stats*(len(FIELDS)+2))()
            self.fn(p.data,t.state,p.n,p.seed,t.menu,p.day,self.mode,stats)
            d = dict(zip(FIELDS+['paid','warned'],stats))
        else:
            d = dict(t.step(),paid=0,warned=0)
        d.update(economy=economy,news=news,choices=1000*(perf_counter()-start))
        return d


def run(n,seed,mode,held,days=32):
    trial = Integrated(n,seed,mode,held)
    start = perf_counter()
    rows = [trial.step() for _ in range(days)]
    ms = 1000*(perf_counter()-start)/days
    p = trial.p
    p.validate()
    s = {k:sum(d[k] for d in rows) for k in rows[0]}
    assert s['start']==s['finish']+s['quit']+s['forced']+rows[-1]['active']
    summary = p.summary()
    return dict(short_per_100=100*summary['short_person_days']/n,
                households_pct=100*summary['households_ever_short']/((n+3)//4),
                fees=s['paid']/n, warned_days=s['warned']/n,
                payroll_pct=100*summary['informed']/n,
                forced=100*s['forced']/(n*days),finished=100*s['finish']/(n*days),
                gap=s['gap']/(n*days),economy_ms=s['economy']/days,
                news_ms=s['news']/days,choices_ms=s['choices']/days,ms=ms)


def windows(n,seed,mode,held,days):
    """Cumulative shortage differences around the missed payday and settlement."""
    trial = Integrated(n,seed,mode,held)
    previous = 0
    result = {}
    first = 1
    for day in range(1,days+1):
        trial.step()
        if day in (6,9,13,32,days):
            total = trial.p.summary()['short_person_days']
            result[f'days_{first}_{day}'] = 100*(total-previous)/n
            previous,first = total,day+1
    trial.p.validate()
    # Packed residents only. Compare households by mean wage before transfers.
    data = trial.p.data
    wages,shorts = data[2::16],data[7::16]
    people = [0,0]
    misses = [0,0]
    for first in range(0,n,4):
        group = wages[first:first+4]
        high = int(sum(group)>=11*len(group))
        people[high] += len(group)
        misses[high] += sum(shorts[first:first+4])
    for j,name in enumerate(('below_11','at_least_11')):
        result[name] = 100*misses[j]/max(1,people[j])
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=10000)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument('--days',type=int,default=32)
    parser.add_argument("--windows",action="store_true")
    args = parser.parse_args()
    if not 1<=args.days<=100000:
        parser.error('invalid day count')
    measure = windows if args.windows else run
    for held in (1,3):
        for mode in MODES:
            rows = [measure(args.n,seed,mode,held,args.days) for seed in args.seeds]
            print(held,mode,{k:round(median(d[k] for d in rows),4) for k in rows[0]},flush=True)
