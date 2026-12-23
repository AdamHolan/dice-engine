"""E6c. Matched trials of project duration and resource costs."""
import argparse
import ctypes as c
from copy import copy
from statistics import median
from time import perf_counter

from preferences import BASE, Experiment, Stats, U, V

# Days, stamina, focus, cash in BASE order.
TERMS = ((3,1,6,1),(4,6,2,3),(2,2,5,2),(1,1,1,2),(2,5,1,0))
CASES = {'control': (False,False,0), 'duration': (True,False,0),
         'daily': (True,True,0), 'forecast': (True,True,1), 'scarcity': (True,True,2)}
FIELDS = 'rest switch gap start finish forced quit lost active'.split()


class Projects:
    def __init__(self,e,case,expedition_days=4,*,held=1,extend=False,anticipate=True):
        if type(held) is not int or not 0 <= held <= 4 or type(extend) is not bool or type(anticipate) is not bool:
            raise ValueError("invalid reward or commitment")
        if expedition_days not in (2,3,4):
            raise ValueError("invalid expedition duration")
        terms = (TERMS[0],(expedition_days,*TERMS[1][1:]),*TERMS[2:])
        multi,priced,self.policy = CASES[case]
        self.menu = b''.join(a+bytes((days if multi else 1,*(cost if priced else [0]*3),
                                    held if days>=3 else 1,extend if days>=3 else False,anticipate))
                             for a,(days,*cost) in zip(BASE.values(),terms))
        self.e = e
        self.state = (c.c_uint8*(10*e.n))()
        init = e.lib.workers_start
        init.argtypes = [V,U,U]
        init.restype = None
        init(self.state,e.n,e.pop.seed)
        self.fn = e.lib.project_day
        self.fn.argtypes = [V,V,U,U,V,c.c_int,c.c_int,V]
        self.fn.restype = None

    def clone(self):
        other = copy(self)
        other.state = type(self.state).from_buffer_copy(self.state)
        return other

    def step(self,bill=0):
        if type(bill) is not int or not 0 <= bill <= 15:
            raise ValueError('invalid bill')
        stats = (Stats*len(FIELDS))()
        e = self.e
        self.fn(e.pop.data,self.state,e.n,e.pop.seed,self.menu,self.policy,bill,stats)
        return dict(zip(FIELDS,stats))


def by_activity(e,case,expedition_days=4):
    trial = Projects(e,case,expedition_days)
    for _ in range(32):
        trial.step()
    counts = [0]*6
    starts = 0
    for _ in range(32):
        trial.step()
        for action,progress in zip(trial.state[4::10],trial.state[6::10]):
            starts += action==2 and progress==1
            if not progress:
                counts[action] += 1
    result = {name:100*counts[i]/(32*e.n) for i,name in enumerate(BASE,1)}
    result["expedition_starts"] = 100*starts/(32*e.n)
    return result


def run(e,case):
    trial = Projects(e,case)
    for _ in range(32):
        warm = trial.step()
    shock = trial.clone().step(8)
    start = perf_counter()
    days = [trial.step() for _ in range(32)]
    ms = 1000*(perf_counter()-start)/len(days)
    s = {k:sum(d[k] for d in days) for k in FIELDS}
    n = e.n*len(days)
    ended = s['finish']+s['forced']+s['quit']
    assert warm['active']+s['start']==ended+days[-1]['active']
    return dict(switch_pct=100*s['switch']/n,rest_pct=100*s['rest']/n,gap=s['gap']/n,
                finished_per_100_days=100*s['finish']/n,
                completion_pct=100*s['finish']/max(1,ended),
                forced_pct=100*s['forced']/max(1,ended),
                lost_per_100_days=100*s['lost']/n,
                extra_forced_pp=100*(shock['forced']-days[0]['forced'])/max(1,warm['active']),
                ms=ms)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=30000)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument("--detail",action="store_true")
    parser.add_argument("--expedition-days",type=int,choices=[2,3,4],default=4)
    args = parser.parse_args()
    if args.expedition_days!=4 and not args.detail:
        parser.error("duration sweep requires --detail")
    measure = (lambda e,case: by_activity(e,case,args.expedition_days)) if args.detail else run
    for case in CASES:
        rows = [measure(Experiment(args.n,seed),case) for seed in args.seeds]
        print(case,{k:round(median(r[k] for r in rows),5) for k in rows[0]},flush=True)
