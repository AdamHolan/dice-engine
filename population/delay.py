"""E6d. Follow fixed-duration start cohorts through their last possible day."""
import argparse
from statistics import median

from projects import Experiment, Projects


def measure(e,case,held,extend,anticipate=True):
    t = Projects(e,case,held=held,extend=extend,anticipate=anticipate)
    for _ in range(32):
        warm = t.step()
    bill = t.clone().step(8)
    days = []
    starts = [0,0]
    finishes = [0,0]
    # An uninterrupted run finishing today must have begun duration-1 days ago.
    for day in range(35):
        d = t.step()
        if day<32:
            days.append(d)
        for action,progress in zip(t.state[4::10],t.state[6::10]):
            if action in (1,2):
                i = action-1
                if progress==1 and day<32:
                    starts[i] += 1
                if progress==0 and 0 <= day-(2+i) < 32:
                    finishes[i] += 1
    n = e.n*32
    result = dict(gap=sum(d['gap'] for d in days)/n,
                  all_finishes=100*sum(d['finish'] for d in days)/n,
                  bill_pp=100*(bill['forced']-days[0]['forced'])/max(1,warm['active']))
    for key,a,b in zip(('archive','expedition'),starts,finishes):
        assert b<=a
        result[key+'_starts'] = 100*a/n
        result[key+'_finishes'] = 100*b/n
        result[key+'_pct'] = 100*b/a if a else None
    return result


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n',type=int,default=5000)
    parser.add_argument("--ignore-bank",action="store_true")
    args = parser.parse_args()
    for case in ('forecast','duration'):
        for held in (1,0,2,3):
            for extend in ((False,) if args.ignore_bank else (False,True)):
                rows = [measure(Experiment(args.n,s),case,held,extend,not args.ignore_bank) for s in (0,1,2,3,4,42)]
                print(case,held,extend,{k:round(median(r[k] for r in rows),4)
                      if all(r[k] is not None for r in rows) else None for k in rows[0]},flush=True)
