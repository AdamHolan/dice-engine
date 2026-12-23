"""E6. Disposable choice and E5 news experiments. Build with make population."""
import argparse
import ctypes as c
import hashlib
import json
from statistics import mean
import time

from pilot import BUILD, Population, TOPICS, U

VALUES, GAP, FIT, ROUTINE = range(4)
POLICIES = ('values', 'gap', 'fit', 'routine')
DRIVES = ('knowledge', 'recognition', 'belonging', 'beauty')
TRAITS = ('patience', 'sociability', 'risk_tolerance', 'precision')
V = c.c_void_p
Stats = c.c_uint64


def action(rewards, cost=4, **ranges):
    if len(rewards) != 4 or set(ranges).difference(TRAITS):
        raise ValueError('unknown axis or missing rewards')
    low, high = zip(*(ranges.get(k, (0,15)) for k in TRAITS))
    if (any(type(x) is not int or not 0 <= x <= 15 for x in (*rewards,*low,*high,cost))
            or any(x > y for x,y in zip(low,high))):
        raise ValueError('invalid opportunity')
    return bytes((*rewards,*low,*high,cost))


# Equal reward totals. The first two activities offer identical rewards.
BASE = {
    'archive': action((4,1,0,0), patience=(11,15), sociability=(0,6), precision=(9,15)),
    'expedition': action((4,1,0,0), sociability=(9,15), risk_tolerance=(11,15)),
    'lecture': action((1,4,0,0), sociability=(10,15)),
    'supper': action((0,0,4,1), sociability=(6,15)),
    'garden': action((1,0,0,4), patience=(7,15)),
}
# Introduced after the baseline. No new resident field.
EXTRA = {'photography': action((2,0,0,3), precision=(10,15))}
NEWS = {
    'payroll': (1,0,3,0), 'festival': (0,0,2,2), 'burglary': (3,0,1,0),
    'development': (2,1,1,0), 'musician': (0,1,0,3), 'house_rumour': (1,3,0,0)
}


class Experiment:
    def __init__(self, n, seed, build=BUILD, wide=0, news=False):
        if news:
            affected = max(1, (n//20+2)//10)
            self.pop = Population(n,seed,0,1,wide,build,affected=affected,pooled=True,
                                  news=2,rules=7,community=7)
        else:
            self.pop = Population(n,seed,0,0,wide,build)
        self.pop.generate()
        self.n = n
        self.lib = self.pop.lib
        for name, args in [('needs_start',[V,U,U]), ('choices',[V,V,U,U,V,U,U,U,V]),
                           ('preference_score',[V,V,V,U]), ('project_interests',[V,U,V])]:
            fn = getattr(self.lib,name)
            fn.argtypes = args
            fn.restype = c.c_int if name == 'preference_score' else None

    def start(self):
        state = (c.c_uint8 * (5*self.n))()
        self.lib.needs_start(state,self.n,self.pop.seed)
        return state

    def step(self, state, policy, loss=0, menu=BASE):
        if (policy not in range(4) or not 0 <= loss <= 15 or not 1 <= len(menu) <= 32
                or not isinstance(state, c.c_uint8 * (5*self.n))
                or any(len(a) != 13 for a in menu.values())):
            raise ValueError('invalid experiment')
        records = b''.join(menu.values())
        stats = (Stats*(len(menu)+6))()
        t = time.perf_counter()
        self.lib.choices(self.pop.data,state,self.n,self.pop.seed,records,len(menu),policy,loss,stats)
        ms = 1000*(time.perf_counter()-t)
        return dict(choices=dict(zip(('rest',*menu),stats)), switches=stats[-5],
                    gaps=dict(zip(DRIVES, stats[-4:])), ms=ms)

    def scores(self, state, i, policy, menu=BASE):
        if not 0 <= i < self.n or not isinstance(state, c.c_uint8 * (5*self.n)):
            raise ValueError('invalid resident')
        if policy not in range(4) or any(len(a) != 13 for a in menu.values()):
            raise ValueError('invalid scoring request')
        last = state[5*i+4]
        return {k:self.lib.preference_score(c.byref(self.pop.data,i*self.pop.size),
                                           c.byref(state,5*i),a,policy)/10000
                - (4 if policy == ROUTINE and last and last != j else 0)
                for j,(k,a) in enumerate(menu.items(), 1)}

    def inspect(self, state, i):
        row = self.pop.record(i)
        return dict(id=i,values=dict(zip(DRIVES,row[22:26])),
                    temperament=dict(zip(TRAITS,(row[j+14] for j in (12,1,13,14)))),
                    satisfaction=dict(zip(DRIVES,state[i*5:i*5+4])),
                    choice=('rest',*BASE,*EXTRA)[state[i*5+4]])

    def run(self, policy, inspect=()):
        state = self.start()
        warmup = [self.step(state,policy) for _ in range(12)]
        shocked = type(state).from_buffer_copy(state)
        control, treated = [], []
        examples = [self.inspect(state,i) for i in inspect]
        for day in range(12):
            control.append(self.step(state,policy))
            treated.append(self.step(shocked,policy,loss=6 if day==0 else 0))
            if day == 0:
                for i, example in zip(inspect,examples):
                    example.update(normal=self.inspect(state,i), loss=self.inspect(shocked,i))
        baseline = warmup + control
        novel = self.step(state,policy,menu=BASE|EXTRA)
        return dict(policy=POLICIES[policy], n=self.n, seed=self.pop.seed,
                    day_ms=round(mean(r['ms'] for r in baseline),3),
                    switch_pct=round(100*mean(r['switches'] for r in baseline[1:])/self.n,2),
                    mean_gap=round(mean(sum(r['gaps'].values()) for r in control)/self.n,3),
                    choices=control[0]['choices'],
                    lecture_delta=[b['choices']['lecture']-a['choices']['lecture']
                                   for a,b in zip(control,treated)],
                    recognition_gap_delta=[b['gaps']['recognition']-a['gaps']['recognition']
                                           for a,b in zip(control,treated)],
                    novel=novel['choices']['photography'], examples=examples,
                    digest=hashlib.sha256(state).hexdigest())


def compare_news(n, seed, build=BUILD):
    results = {}
    for name in ('e5','projected'):
        exp = Experiment(n,seed,build,news=True)
        pop = exp.pop
        if name == 'projected':
            topics = b''.join(action(NEWS[t]) for t in TOPICS)
            exp.lib.project_interests(pop.data,n,topics)
        pop.advance(30)
        pop.validate()
        results[name] = pop.topic_counts()
        if name == 'e5':
            reference = pop
        else:
            changed = [0] * len(TOPICS)
            stride = pop.size // 4
            for i in range(n):
                changed[0] += bool(reference.data[i*stride+12]) != bool(pop.data[i*stride+12])
                for t in range(1,len(TOPICS)):
                    j = 10*i + 2*(t-1)
                    changed[t] += bool(reference.news[j]) != bool(pop.news[j])
            results['changed_listeners'] = dict(zip(TOPICS, changed))
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--count',type=int,default=10000)
    parser.add_argument('--seeds',type=int,nargs='+',default=[42])
    parser.add_argument('--inspect',type=int,nargs='+',default=[])
    parser.add_argument('--compare-news',action='store_true')
    args = parser.parse_args()
    if not 5 <= args.count <= 1000000 or any(not 0 <= s < 2**32 for s in args.seeds):
        parser.error('invalid population size or seed')
    if any(not 0 <= i < args.count for i in args.inspect):
        parser.error('invalid resident id')
    for seed in args.seeds:
        experiment = Experiment(args.count,seed)
        for policy in range(4):
            print(json.dumps(experiment.run(policy,args.inspect)),flush=True)
        del experiment
        if args.compare_news:
            print(json.dumps(dict(seed=seed,news=compare_news(args.count,seed))),flush=True)
