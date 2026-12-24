"""ENV12. Reassign one C1 yard shift at a time on the frozen kitchen orders."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import sys

LAND = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(LAND / 'env11'), str(LAND / 'env8')]
from orders import inputs, kiln, village, SAMPLES, DAYS, ENV3
from reserves import fork, miss_shift

ENV11 = 'cb1e5fe3d74144ac5980b678b1dc0abdd127e82d23c5662f44dfb3dc35e6e58a'
ROSTERS = {'west': (0,), 'relief': (0, 1), 'east': (1,)}
FULL = (True,) * kiln.DAYS


def branch(t):
    """ENV8's economy copy plus C1 encounter state through the coming window."""
    end = t.p.day + kiln.DAYS
    if end > t.days or t.closure:
        raise ValueError('expected an uninterrupted C1 window')
    other = fork(t)
    other.days = end
    for name in ('data', 'actions', 'cohort'):
        buf = getattr(t, name)
        setattr(other, name, type(buf).from_buffer_copy(buf))
    for name in ('history', 'meetings'):
        buf = getattr(t, name)
        setattr(other, name, (buf._type_ * (t.p.n * end)).from_buffer_copy(buf))
    return other


def roster(v):
    return [v.job.index(yard) for yard in v.work[6:8]]


def available(t, i):
    return not (t.accounts[4*i+3] & 255)


def calendar(t, workers, priority, trace=None):
    """Read the morning commitments, release at most one worker, then settle C1."""
    stride = t.p.size // 4
    wages = [t.p.data[stride*i+2] for i in workers]
    away, shifts = [], []
    displaced = 0
    for _ in range(kiln.DAYS):
        busy = [i for i in workers if not available(t, i)]
        if busy != [i for i in workers if t.t.state[10*i+4] == 2]:
            raise ValueError('morning commitment differs from previous expedition')
        away.append(busy)
        chosen = next((j for j in priority if workers[j] not in busy), None)
        worker = workers[chosen] if chosen is not None else None
        shifts.append(worker)
        before = [t.p.data[stride*i+3] for i in workers]
        if worker is not None:
            miss_shift(t, worker)
            displaced += wages[chosen]
        t.step()
        if trace is not None:
            trace.update(bytes(t.actions))
        for i, old, wage in zip(workers, before, wages, strict=True):
            expected = old if i in busy or i == worker else old + wage
            if t.p.data[stride*i+3] != expected:
                raise ValueError('shift and payroll disagree')
    return dict(away=away, shifts=shifts, displaced=displaced,
                earned=sum(t.p.data[stride*i+3] for i in workers),
                short=t.p.data[7::stride])


def losses(notice, staff):
    missed = [day for day, present in enumerate(staff, 1) if not present]
    extra = kiln.EXTRA * sum(notice <= day < notice + kiln.DURATION for day in missed)
    return dict(standing=len(missed), extra=extra)


def windows(seed, layout, build, wide, pairs, reference):
    v = village.Village(seed, layout == 'bridge', build, wide, days=DAYS)
    t = v.t
    workers = roster(v)
    wages = [t.p.data[i*(t.p.size//4)+2] for i in workers]
    trace = sha256()
    rows = []
    for pair in pairs:
        notice = pair[layout]
        if pair['first'] != t.p.day+1 or not 2 <= notice <= kiln.DAYS-kiln.DURATION:
            raise ValueError('unexpected ENV11 date')
        copies = {key: branch(t) for key in ROSTERS}
        control = calendar(t, workers, (), trace)
        row = dict(seed=seed, layout=layout, first=pair['first'], notice=notice,
                   workers=workers, wages=wages, away=control['away'])
        for key, priority in ROSTERS.items():
            run = calendar(copies[key], workers, priority)
            copies[key].validate()
            run['earned_loss'] = control['earned'] - run.pop('earned')
            run['short_changes'] = [[i, new-old] for i, (new, old) in enumerate(
                zip(run.pop('short'), control['short'], strict=True)) if new != old]
            run['short_delta'] = sum(delta for _, delta in run['short_changes'])
            fixed = [any(workers[j] not in busy for j in priority) for busy in control['away']]
            actual = [i is not None for i in run['shifts']]
            run['freed'] = sum(b and not a for a, b in zip(fixed, actual))
            run['new_conflicts'] = sum(a and not b for a, b in zip(fixed, actual))
            run['fixed'] = losses(notice, fixed)
            run.update(losses(notice, actual))
            row[key] = run
        rows.append(row)
    t.validate()
    binding = inputs.canonical([v.homes, v.job, v.work, v.venue, t.visits[1::3]])
    if (trace.hexdigest() != reference['trace'] or
            sha256(binding.encode()).hexdigest() != reference['binding']):
        raise ValueError('untouched village differs from ENV11')
    return rows


def route(road, restored, notice, staff):
    """Seconds per load include handling. Only today's staffed porter can decide."""
    if len(staff) != kiln.DAYS or road*(1+kiln.EXTRA) > kiln.SHIFT_S:
        raise ValueError('invalid shift calendar or road')
    opened = paid = None
    yard = gain = post = remaining = 0
    for day, present in enumerate(staff, 1):
        if day == notice:
            remaining = kiln.DURATION
        due = 1 + (kiln.EXTRA if remaining else 0)
        committed = kiln.DAYS-day+1 + remaining*kiln.EXTRA
        if remaining:
            remaining -= 1
        if not present:
            continue
        if not opened and kiln.decide(committed, due, road-restored,
                                      restored, kiln.SHIFT_S) == 'clear':
            opened = day
        spent = due * (restored if opened else road)
        if day == opened:
            spent += kiln.CLEAR_S
        if spent > kiln.SHIFT_S:
            raise ValueError('overbooked shift')
        yard += kiln.SHIFT_S - spent
        gain += due*road - spent
        if gain > 0 and not paid:
            paid = day
        if opened and day >= notice + kiln.DURATION:
            post += due
    return dict(opened=opened, paid=paid, yard_s=yard, gain_s=gain, post=post)


def load(build, name, digest):
    raw = (build / name / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != digest:
        raise ValueError(f'expected the frozen {name} ledger')
    return json.loads(raw)


def costs(survey, orders):
    by_seed = {r['seed']: r for r in survey['rows'] if 'runs' in r}
    sites = []
    for hill in orders['hills']:
        row = by_seed[hill['seed']]
        road, restored = (sum(row[k])+kiln.HANDLING_S for k in ('blocked_s', 'restored_s'))
        if row['site'] != hill['site'] or road-restored != hill['saving_s']:
            raise ValueError('mismatched hill')
        for key, expected in hill['runs'].items():
            if key != 'none' and route(road, restored, int(key), FULL) != expected:
                raise ValueError('guaranteed service differs from ENV11')
        sites.append(dict(seed=row['seed'], road=road, restored=restored))
    return sites


def crossings(sites, notice, staff):
    counts = Counter(comparisons=len(sites), open=0, lost=0, delayed=0,
                     negative_gain=0, break_even=0, gain_s=0, served_last=0)
    for site in sites:
        road, restored = site['road'], site['restored']
        base = route(road, restored, notice, FULL)['opened']
        result = route(road, restored, notice, staff)
        day = result['opened']
        if day and (not base or day < base):
            raise ValueError('unexpected earlier opening')
        if base and not day:
            counts['lost'] += 1
        if day:
            counts['open'] += 1
            counts['delayed'] += day > base
            counts['negative_gain'] += result['gain_s'] < 0
            counts['break_even'] += result['gain_s'] == 0
            counts['gain_s'] += result['gain_s']
            counts['served_last'] += staff[-1]
    return counts


def summarize(rows, sites):
    schedules = {}
    totals = {}
    for layout in ('original', 'bridge'):
        totals[layout] = {}
        subset = [r for r in rows if r['layout'] == layout]
        for key in ('guaranteed', *ROSTERS):
            counts = Counter(windows=len(subset))
            for row in subset:
                staff = FULL
                if key in ROSTERS:
                    run = row[key]
                    staff = tuple(i is not None for i in run['shifts'])
                    for field in ('displaced', 'earned_loss', 'short_delta', 'standing', 'extra',
                                  'freed', 'new_conflicts'):
                        counts[field] += run[field]
                    counts['failed_orders'] += run['extra'] > 0
                    counts['more_shortages'] += run['short_delta'] > 0
                    counts['fixed_standing'] += run['fixed']['standing']
                    counts['fixed_extra'] += run['fixed']['extra']
                counts['staffed'] += sum(staff)
                case = row['notice'], staff
                if case not in schedules:
                    schedules[case] = crossings(sites, *case)
                counts.update(schedules[case])
            totals[layout][key] = counts
    return totals


def experiment(build, wide=0):
    orders = load(build, 'env11', ENV11)
    sites = costs(load(build, 'env3', ENV3), orders)
    samples = {}
    for name, seeds in SAMPLES.items():
        sample = orders['samples'][name]
        rule = sample['trials'][0]
        if rule['carts'] != 48 or not rule['rounded']:
            raise ValueError('expected primary kitchen rule')
        rows = []
        for seed, pop in zip(seeds, sample['villages'], strict=True):
            if seed != pop['seed']:
                raise ValueError('unexpected village')
            pairs = [p for p in rule['pairs'] if p['seed'] == seed]
            a, b = (windows(seed, k, build, wide, pairs, pop[k]) for k in ('original', 'bridge'))
            if a[0]['workers'] != b[0]['workers'] or a[0]['wages'] != b[0]['wages']:
                raise ValueError('different workers')
            rows.extend(a+b)
        samples[name] = dict(rows=rows, totals=summarize(rows, sites))
    return dict(orders=ENV11, survey=ENV3, sites=sites, excluded=orders['excluded'], samples=samples)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env12'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print('sample     map       roster     shifts  missed base/extra  displaced  earned loss  open  lost  late  negative')
    for sample, trials in data['samples'].items():
        for layout, results in trials['totals'].items():
            for key, t in results.items():
                print(f"{sample:10} {layout:8}  {key:10} {t['staffed']:6} {t['standing']:10}/{t['extra']:<5}"
                      f" {t['displaced']:10} {t['earned_loss']:12} {t['open']:5} {t['lost']:5}"
                      f" {t['delayed']:5} {t['negative_gain']:9}")
