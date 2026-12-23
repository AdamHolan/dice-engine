"""Paired anonymous cash shocks in independent copies of village 5."""
from collections import Counter, deque
import ctypes as c
from hashlib import sha256
import json
from pathlib import Path
from random import Random
from statistics import median
import sys
from time import perf_counter

from village_candidates import generate, day as founding
from village_link import village
from lasting import Memory
from venue import group

CHECKS = (1, 7, 30, 90, 365)
CASES = dict(control=0, small=8, large=40, local=40, export=40)
OUTPUT = Path(__file__).with_name('ripple.json')


class Purse:
    def __init__(self, model):
        self.model = model
        self.net = (c.c_int32*model.p.n)()
        self.held = self.exported = 0

    def move(self, person, amount):
        # Signed from the resident's perspective. Never net against service sales.
        p = self.model.p
        if not 0 <= person < p.n or type(amount) is not int:
            raise ValueError('invalid transfer')
        k = person*(p.size//4)+6
        if not 0 <= p.data[k]+amount < 2**32 or self.held < amount:
            raise ValueError('unfunded transfer')
        if not -2**31 <= self.net[person]+amount < 2**31:
            raise ValueError('flow overflow')
        self.net[person] += amount
        self.held -= amount
        p.data[k] += amount

    def validate(self):
        if sum(self.net)+self.held+self.exported or min(self.held,self.exported)<0:
            raise ValueError('unbalanced visitor purse')
        self.model.validate(external=self.net)


def bind(record, build, seed):
    return founding.bind(record, record['run'], seed, build, 0, founding.membership(record), False)[0]


def known(memory):
    return {(i,j) for i,peers in enumerate(memory.known) for j in peers}


def simulate(record, build, seed, case, victim=0, seller=0, checks=CHECKS, base=None):
    t = bind(record,build,seed)
    p = t.p
    ids = range(p.n)
    homes = p.data[::16]
    doors = {h['id']: h['door'] for h in record['run']['history']}
    excluded = [p.data[16*i+10:16*i+12] for i in ids]
    towns = [0]*p.n
    purse = Purse(t)
    purse.move(victim,-CASES[case])
    direct = {homes[victim]}
    if case=='local':
        if homes[seller] in direct:
            raise ValueError('seller must live elsewhere')
        direct.add(homes[seller])
    # Familiarity is measured downstream, never fed back to choices or news.
    live, fixed = Memory(p.n,'three'), Memory(p.n,'three')
    timeline, snapshots, metrics = [], {}, []
    ever, indirect, totals = set(), set(), Counter(lost=0,gained=0,unchanged_sites_lost=0)
    recent = deque(maxlen=30)
    prior_fees = [0]*p.n
    trace = sha256()
    news = sha256()
    first = None
    for day in range(1, max(checks)+1):
        if day==2:
            if case=='local':
                purse.move(seller,purse.held)
            elif case=='export':
                purse.exported, purse.held = purse.held, 0
        t.step()
        actions = bytes(t.t.state[4::10])
        labels = bytes(0 if not a else 1+founding.DEST[a-1] for a in actions)
        peers = group(ids,towns,labels,homes,excluded,day,'stable')
        balances = p.data[6::16]
        receipts = t.accounts[::4]
        short = p.data[7::16]
        trace.update(bytes(p.data))
        trace.update(bytes(t.accounts))
        trace.update(bytes(t.t.state))
        news.update(bytes(p.news))
        for i,j in enumerate(peers):
            live.update(day,i,j)
        if base is None:
            timeline.append((actions, labels, peers, balances, receipts, short))
        else:
            old, sites, partners, cash, fees, missed = base['timeline'][day-1]
            changed = {i for i in ids if actions[i]!=old[i]}
            recent.append(changed)
            ever.update(changed)
            outside = {i for i in changed if homes[i] not in direct}
            indirect.update(outside)
            if outside and first is None:
                i = min(outside)
                first = dict(day=day,person=i,home=homes[i],actions=[old[i],actions[i]],
                             balance_delta=balances[i]-cash[i],receipts_delta=receipts[i]-fees[i],
                             prior_receipts_delta=prior_fees[i])
            prior_fees = [x-y for x,y in zip(receipts,fees)]
            totals['choices'] += len(changed)
            totals['missed_visits'] += sum(bool(old[i]) and not actions[i] for i in changed)
            totals['extra_visits'] += sum(bool(actions[i]) and not old[i] for i in changed)
            for i,j in enumerate(partners):
                # Keep existing opportunities only if both still visit that site.
                still = j>=0 and labels[i]==sites[i] and labels[j]==sites[j]
                fixed.update(day,i,j if still else -1)
                if j!=peers[i]:
                    totals['lost'] += j>=0
                    totals['gained'] += peers[i]>=0
                    totals['unchanged_sites_lost'] += still
        if day in checks:
            purse.validate()
            if base is None:
                snapshots[day] = known(live)
                continue
            changes = known(live)^base['known'][day]
            origin = doors[homes[victim]]
            w = 161
            far = max((((doors[homes[i]]%w-origin%w)**2+(doors[homes[i]]//w-origin//w)**2)**.5
                       for i in indirect),default=0)
            metrics.append(dict(day=day,**totals,today=len(changed),recent=len(set().union(*recent)),ever=len(ever),
                indirect=len(indirect),indirect_today=len(outside),far_m=round(far*10),
                cash_changed=sum(x!=y for x,y in zip(balances,cash)),
                receipts_changed=sum(x!=y for x,y in zip(receipts,fees)),
                shortage_delta=sum(short)-sum(missed),
                recognition=len(changes),fixed_recognition=len(known(fixed)^base['known'][day]),
                held=purse.held,exported=purse.exported))
    return dict(metrics=metrics,first=first,trace=trace.hexdigest(),news=news.hexdigest(),
                timeline=timeline,known=snapshots)


def experiment(build, seeds=(7,8,9), checks=CHECKS, count=9):
    _, record = generate(5,build)
    pin = village()
    assert record['id']==pin['trial'] and pin['width']==161 and pin['metres']==10
    rows = []
    for index,seed in enumerate(seeds):
        baseline = simulate(record,build,seed,'control',checks=checks)
        if seed==7 and max(checks)>=60:
            assert sha256(b''.join(row[0] for row in baseline['timeline'][:60])).hexdigest()==pin['trace']
        rng = Random(7100+seed)
        for home in record['roster'][index::len(seeds)][:count]:
            victim = rng.randrange(home['start'],home['end'])
            seller = rng.choice([i for i,h in enumerate(pin['homes']) if h!=home['id']])
            trials = {}
            for case in ('small','large','local','export'):
                result = simulate(record,build,seed,case,victim,seller,checks,baseline)
                assert result['news']==baseline['news']
                trials[case] = {k:result[k] for k in ('metrics','first','trace')}
            assert trials['large']['trace']==trials['export']['trace']
            assert trials['local']['metrics'][0]['today']==trials['large']['metrics'][0]['today']
            rows.append(dict(seed=seed,victim=victim,home=home['id'],seller=seller,trials=trials))
        print('Completed population seed',seed,flush=True)
    return dict(trial=pin['trial'],amounts=CASES,checks=checks,rows=rows)


def summary(report):
    for case in ('small','large','local','export'):
        for n,d in enumerate(report['checks']):
            group_rows = [r['trials'][case]['metrics'][n] for r in report['rows']]
            print(case,d,*(f'{k}={median(r[k] for r in group_rows)}' for k in
                ('ever','indirect','today','cash_changed','lost','recognition','fixed_recognition')),
                'spread',sum(r['indirect']>0 for r in group_rows))


if __name__=='__main__':
    start = perf_counter()
    report = experiment(Path(sys.argv[1]).resolve())
    OUTPUT.write_text(json.dumps(report,separators=(',',':'))+'\n')
    summary(report)
    print(round(perf_counter()-start,2),'seconds')
