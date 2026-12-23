"""E6b. Paired daily decisions with different adaptation rates and soft plans."""
import argparse
from itertools import groupby
import ctypes as c
import json
from statistics import median
from time import perf_counter

from preferences import BASE, Experiment, Stats, U, V


class Trial:
    def __init__(self, experiment, slow=False, bonus=0):
        if slow not in (0, 1) or type(bonus) is not int or not 0 <= bonus <= 32:
            raise ValueError('invalid dynamics')
        self.e, self.slow, self.bonus = experiment, slow, bonus
        self.state = experiment.start()
        for j in range(4):
            self.state[j::5] = [4*x for x in self.state[j::5]]
        self.history = (c.c_uint8 * (2*experiment.n))()
        self.fn = experiment.lib.dynamics
        self.fn.argtypes = [V,V,U,U,V,U,U,V,V,U,c.c_int]
        self.fn.restype = None

    def step(self, loss=0):
        if type(loss) is not int or not 0 <= loss <= 15:
            raise ValueError('invalid loss')
        stats = (Stats*(len(BASE)+10))()
        e = self.e
        self.fn(e.pop.data,self.state,e.n,e.pop.seed,b''.join(BASE.values()),len(BASE),
                loss,stats,self.history,self.slow,self.bonus)
        return stats[:]


def streaks(e, slow, bonus):
    """Count completed active runs, excluding both censored window edges."""
    t = Trial(e, slow, bonus)
    for _ in range(32):
        t.step()
    days = []
    for _ in range(32):
        t.step()
        days.append(bytes(t.state[4::5]))
    lengths = [0]*33
    for person in zip(*days):
        runs = [(a,len(list(g))) for a,g in groupby(person)]
        for activity, length in runs[1:-1]:
            if activity:
                lengths[length] += 1
    return dict(three_day_pct=100*lengths[3]/max(1,sum(lengths)))


def run(e, slow, bonus):
    control = Trial(e, slow, bonus)
    for _ in range(32):
        control.step()
    treated = Trial(e, slow, bonus)
    treated.state[:] = control.state
    treated.history[:] = control.history
    start = perf_counter()
    days = [control.step() for _ in range(32)]
    ms = (perf_counter()-start)*1000/len(days)
    sums = list(map(sum,zip(*days)))
    n = e.n*len(days)
    shocks = [treated.step(6 if i == 0 else 0) for i in range(len(days))]
    delta = [(b[-7]-a[-7])/(4*e.n) for a,b in zip(days, shocks)]
    lecture = 1+list(BASE).index('lecture')
    return dict(switch_pct=100*sums[-9]/n, rest_pct=100*sums[0]/n,
                active_switch_pct=100*sums[-3]/max(1,sums[-4]),
                aba_pct=100*sums[-1]/max(1,sums[-2]), gap=sum(sums[-8:-4])/(4*n),
                extra_lecture_pp=100*(shocks[0][lecture]-days[0][lecture])/e.n,
                excess_day1=delta[0], excess_day12=delta[11], excess_day32=delta[-1],
                abs_gap_days=sum(map(abs,delta)), ms=ms)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=30000)
    parser.add_argument('--seeds',type=int,nargs='+',default=[0,1,2,3,4,42])
    parser.add_argument('--bonus',type=int,nargs='+',default=[0,6])
    parser.add_argument("--streaks", action="store_true")
    args = parser.parse_args()
    for slow in (False, True):
        for bonus in args.bonus:
            measure = streaks if args.streaks else run
            rows = [measure(Experiment(args.n,seed),slow,bonus) for seed in args.seeds]
            print(json.dumps(dict(slow=slow,bonus=bonus,**{
                k:round(median(row[k] for row in rows),4) for k in rows[0]})),flush=True)
