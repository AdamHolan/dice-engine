"""ENV9. What comes home after a fixed ENV8 return trip?"""
from collections import Counter
import ctypes as c
from hashlib import sha256
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env8'))
import reserves as s

ENV8 = 'c8cbbf982b67d0aae6aa42c401ba37b563940273669413f2b0695623d0b19d22'
DEPOSITS = (32, 35)
PORTIONS = (0, 2, 4, 8)
FULL = 8


def household(owner):
    first = owner // 4 * 4
    return range(first, first + 4)


def economy(seed, build, wide):
    trial = s.r.Economy(s.r.N, seed, 'late', build=build, wide=wide)
    p = trial.p
    # Use the native indexed household path so signed external flows can
    # be audited. Preserve the original IDs, contacts and member order.
    if p.data[::p.size//4] != [i // 4 for i in range(p.n)]:
        raise ValueError('expected the original E7b homes')
    trial.members = (c.c_uint32 * p.n)(*range(p.n))
    p.lib.household_day.argtypes = p.lib.account_day.argtypes + [c.c_void_p]
    p.lib.household_validate.argtypes = p.lib.validate_accounts.argtypes + [c.c_void_p] * 2
    return trial


def breakfast(trial, owner, amount):
    """Prepay at most the base essentials bill immediately before settlement."""
    if amount not in PORTIONS:
        raise ValueError('invalid portion')
    p = trial.p
    stride = p.size // 4
    flow = (c.c_int32 * p.n)()
    for i in household(owner):
        flow[i] = amount
        p.data[i*stride+6] += amount
    events = s.advance(trial)
    return events, flow


def resources(trial, owner):
    p = trial.p
    cash = pending = 0
    for i in household(owner):
        slot = i * (p.size // 4)
        cash += p.data[slot+6]
        pending += p.data[slot+3] - p.data[slot+4]
    return cash, cash + pending


def alternatives(start, owner, baseline, reference, empty):
    """One shift lost in every copy. Goods only arrive after the trip."""
    returned = s.fork(start)
    s.miss_shift(returned, owner)
    on_trip = s.advance(returned)
    day = returned.p.day
    cash, total = resources(reference, owner)
    outcomes = []
    for amount in PORTIONS:
        trial = s.fork(returned)
        events, flow = breakfast(trial, owner, amount)
        events.update(on_trip)
        while trial.p.day < s.END:
            events.update(s.advance(trial))
        trial.validate(external=flow)
        added = sorted(events - baseline)
        relieved = sorted(e for e in baseline - events if e[0] >= day)
        if not amount and (added != list(map(tuple, empty['added'])) or
                           relieved != list(map(tuple, empty['relieved']))):
            raise ValueError('empty trip differs from ENV8')
        money, wealth = resources(trial, owner)
        outcomes.append(dict(portion=amount, cash=money-cash, resources=wealth-total,
                             added=added, relieved=relieved))
    return dict(day=day, wage=start.p.data[owner*(start.p.size//4)+2], outcomes=outcomes)


def replay(pop, index, deposit, build, wide):
    shifts = [row['reserve'] for row in pop['windows'][index]]
    trial = economy(pop['seed'], build, wide)
    baseline = set()
    starts = {}
    for _ in range(s.r.DEPOSIT_DAY):
        trial.step()
    while trial.p.day < s.END:
        if trial.p.day - deposit + 1 in s.r.SHIFTS:
            starts[trial.p.day + 1] = s.fork(trial)
        baseline.update(s.advance(trial))
    trial.validate()
    if sorted(baseline) != list(map(tuple, pop['baseline'])):
        raise ValueError('baseline differs from ENV8')
    changes = {(row['owner'], row['day']): row for row in pop['changes']}
    trips = []
    for i, shift in enumerate(shifts):
        if shift is None:
            trips.append(None)
            continue
        day = deposit + shift
        trips.append(alternatives(starts[day], i, baseline, trial, changes[i, day]))
    return dict(seed=pop['seed'], trips=trips)


def metrics(owner, outcome):
    home = household(owner)
    value = outcome['resources']
    row = Counter(ahead=int(value > 0), even=int(value == 0), behind=int(value < 0),
                  resources=value, cash=outcome['cash'], supplied=4 * outcome['portion'])
    for key in ('added', 'relieved'):
        local = sum(i in home for _, i in outcome[key])
        row[key] = local
        row[key + '_trips'] = int(local > 0)
        row[key + '_outside'] = len(outcome[key]) - local
    return row


def compare_empty(owner, empty, out):
    """Cancel resident-days shared by both copies, including baseline shortages."""
    def home_events(row, key):
        return {(day, i) for day, i in row[key] if i in household(owner)}

    lost = home_events(empty, 'added')
    kept = home_events(out, 'added')
    spared = home_events(empty, 'relieved')
    helped = home_events(out, 'relieved')
    delta = out['resources'] - empty['resources']
    return Counter(ahead=int(delta > 0), even=int(delta == 0), behind=int(delta < 0),
                   resources=delta, prevented=len(lost - kept) + len(helped - spared),
                   introduced=len(kept - lost) + len(spared - helped))


def summarize(pops, deposit, sites, expected):
    # Accumulate each trip once per portion, then cross those sums with the
    # ten placements. No household chooses a departure based on wetness.
    bins = {(shift, amount): Counter() for shift in s.r.SHIFTS for amount in PORTIONS}
    paired = {str(n): Counter() for n in PORTIONS}
    skipped = 0
    for pop in pops:
        for i, trip in enumerate(pop['trips']):
            if trip is None:
                skipped += 1
                continue
            for out in trip['outcomes']:
                bins[trip['day'] - deposit, out['portion']].update(metrics(i, out))
                paired[str(out['portion'])].update(compare_empty(i, trip['outcomes'][0], out))
    uniform = {}
    for amount in PORTIONS:
        overall = Counter()
        for shift in s.r.SHIFTS:
            overall.update(bins[shift, amount])
        uniform[str(amount)] = dict(overall)
    if any(uniform['0'][k] != v for k, v in expected['shortages'].items()):
        raise ValueError('unmatched empty-trip totals')

    results = {}
    for place in s.r.PLACES:
        results[place] = {}
        for wet in PORTIONS:
            counts = Counter(no_trip=skipped * len(sites))
            for cases in sites.values():
                for option in cases[place]['options']:
                    shift = option['step'] - s.r.DEPOSIT_STEP
                    if shift not in s.r.SHIFTS:
                        continue
                    amount = {'dry': FULL, 'wet': wet, 'left': 0}[option['outcome']]
                    counts.update(bins[shift, amount])
            physical = expected['whole'][place]
            if (counts['no_trip'] != physical['no_trip'] or
                    counts['supplied'] != 4 * (FULL * physical['dry'] + wet * physical['wet'])):
                raise ValueError('provisions disagree with ENV8 retrievals')
            results[place][str(wet)] = dict(counts)
    return dict(uniform=uniform, versus_empty=paired, physical=expected['whole'], placements=results)


def experiment(build, wide=0):
    raw = (build / 'env8' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV8:
        raise ValueError('expected the frozen ENV8 ledger')
    old = json.loads(raw)
    sites = s.r.placements(build)
    rows = []
    for name in ('matched', 'diagnostic'):
        sample = old[name]
        for index, window in enumerate(sample['windows']):
            deposit = window['deposit_day']
            if deposit not in DEPOSITS:
                continue
            pops = [replay(pop, index, deposit, build, wide) for pop in sample['populations']]
            summary = summarize(pops, deposit, sites, window['arms']['reserve'])
            rows.append(dict(sample=name, deposit=deposit, populations=pops, **summary))
    return dict(source=ENV8, end_day=s.END, windows=rows)


def table(data):
    lines = []
    for w in data['windows']:
        lines.append(f"{w['sample']} deposited day {w['deposit']} | same departure, per-person portion")
        lines.append(' units   ahead    even  behind    new short days    relieved    new elsewhere')
        for size, row in w['uniform'].items():
            lines.append(f"{size:>6} {row['ahead']:7} {row['even']:7} {row['behind']:7}"
                         f" {row['added']:17} {row['relieved']:11} {row['added_outside']:16}")
        lines.append('Short person-days prevented / introduced against returning empty')
        for size, row in w['versus_empty'].items():
            lines.append(f"{size:>6} {row['prevented']:9} / {row['introduced']}")
        lines.append('Trips ahead across ten sites | wet portion 0 / 2 / 4 / 8')
        for place, choices in w['placements'].items():
            lines.append(f"{place:32} " + ' '.join(f"{v['ahead']:7}" for v in choices.values()))
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else s.r.inputs.BUILD
    data = experiment(root)
    folder = root / 'env9'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(s.r.inputs.canonical(data) + '\n')
    print(table(data))
