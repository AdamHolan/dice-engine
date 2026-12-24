"""ENV8. Pay for a single return shift in disposable E7b histories."""
from collections import Counter
from copy import copy
from hashlib import sha256
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env7'))
import return_trip as r

ENV7 = '1ff4fa63b50c1779f1d0fbb549f8e51922d8f96ce74966c6f712fa34e875ae26'
WEEK = 7
DAYS = range(r.DEPOSIT_DAY + 1, r.DEPOSIT_DAY + max(r.OFFSETS) + max(r.SHIFTS) + 1)
# Include the six spending days after the last affected paycheck on day 42.
END = 48
POLICIES = ('personal', 'household', 'reserve', 'ten', 'forecast')
EXTRA_SEEDS = range(100, 164)
EXTRA_OFFSETS = (0, 3)


def fork(trial):
    """Copy the mutable E7b state. Share only read-only configuration and native code."""
    other = copy(trial)
    other.p = copy(trial.p)
    for field in ('data', 'news', 'groups', 'sources'):
        buf = getattr(trial.p, field)
        setattr(other.p, field, type(buf).from_buffer_copy(buf))
    other.t = trial.t.clone()
    other.t.e = copy(trial.t.e)
    other.t.e.pop = other.p
    other.accounts = type(trial.accounts).from_buffer_copy(trial.accounts)
    return other


def payday(day):
    return day + (-day) % WEEK


def observe(trial, members):
    """Household resources just before today's pay, expenses and activities."""
    p = trial.p
    stride = p.size // 4
    cash = unpaid = scheduled = usual = 0
    for person in members:
        i = person['id']
        home, _, wage, earned, paid, _, balance = p.data[i*stride:i*stride+7]
        away = trial.accounts[4*i+3] & 255
        if (home, wage, away) != (person['home'], person['wage'], person['away'][p.day-r.DEPOSIT_DAY]):
            raise ValueError('roster differs from ENV7')
        cash += balance
        unpaid += earned - paid
        scheduled += 0 if away else wage
        usual += wage
    return dict(cash=cash, unpaid=unpaid, scheduled=scheduled, usual=usual, members=len(members))


def affordable(day, budget, wage, cost=8, forecast=False):
    """Owner is present. Other scheduled workers earn today. Payday precedes spending."""
    wait = payday(day) - day
    daily = cost * budget['members']
    if budget['cash'] < daily * wait:
        return False
    income = budget['unpaid'] + budget['scheduled'] - wage
    if forecast:
        income += wait * budget['usual']
    return budget['cash'] + income >= daily * (wait + WEEK)


def first_trip(owner, budgets, offset, **policy):
    for shift in r.SHIFTS:
        index = offset + shift - 1
        if not owner['away'][index] and affordable(DAYS[index], budgets[index], owner['wage'], **policy):
            return shift
    return None


def choose(people, budgets, offset):
    for p, old in zip(people, r.departures(people, offset), strict=True):
        home = budgets[p['home']]
        yield dict(personal=old['personal'], household=old['household'],
                   reserve=first_trip(p, home, offset),
                   ten=first_trip(p, home, offset, cost=10),
                   forecast=first_trip(p, home, offset, forecast=True))


def advance(trial):
    """Record each resident-day with unmet essentials, including repeated shortages."""
    p = trial.p
    stride = p.size // 4
    before = p.data[7::stride]
    stats = trial.step()
    events = {(p.day, i) for i, (a, b) in enumerate(zip(before, p.data[7::stride])) if b > a}
    if len(events) != stats['short']:
        raise ValueError('shortage counter mismatch')
    return events


def miss_shift(trial, owner):
    # Low byte is Account.away. Leave pending deductions and stress intact.
    index = 4 * owner + 3
    if trial.accounts[index] & 255:
        raise ValueError('shift already committed')
    trial.accounts[index] |= 1
    trial.assigned += 1


def replay(start, owner, baseline, paid):
    """One alternative trip. The same lost shift applies at every placement."""
    trip = fork(start)
    day = trip.p.day + 1
    i = owner['id']
    miss_shift(trip, i)
    events = set()
    while trip.p.day < END:
        events.update(advance(trip))
        if trip.p.day == payday(day):
            loss = paid[trip.p.day][i] - trip.p.data[i*(trip.p.size//4)+4]
            if loss != owner['wage']:
                raise ValueError('expected exactly one shift deducted on payday')
    trip.validate()
    unchanged = {e for e in baseline if e[0] >= day}
    return dict(owner=i, day=day, added=sorted(events - unchanged), relieved=sorted(unchanged - events))


def population(pop, offsets, build, wide):
    people = pop['people']
    homes = r.households(people)
    trial = r.Economy(len(people), pop['seed'], 'late', build=build, wide=wide)
    starts, paid, baseline = {}, {}, set()
    budgets = {h: [] for h in homes}
    for _ in range(r.DEPOSIT_DAY):
        trial.step()
    while trial.p.day < END:
        day = trial.p.day + 1
        if day in DAYS:
            starts[day] = fork(trial)
            for h, members in homes.items():
                budgets[h].append(observe(trial, members))
        baseline.update(advance(trial))
        trial.validate()
        if day == payday(day):
            paid[day] = trial.p.data[4::trial.p.size//4]

    windows = [list(choose(people, budgets, offset)) for offset in offsets]
    needed = {(i, r.DEPOSIT_DAY + offset + shift)
              for offset, trips in zip(offsets, windows, strict=True) for i, row in enumerate(trips)
              for shift in row.values() if shift is not None}
    changes = [replay(starts[day], people[i], baseline, paid) for i, day in sorted(needed)]
    return dict(seed=pop['seed'], budgets=budgets, windows=windows,
                baseline=sorted(baseline), changes=changes)


def exposure(people, trial, index, deposit, policy):
    changes = {(c['owner'], c['day']): c for c in trial['changes']}
    counts = Counter()
    for person, row in zip(people, trial['windows'][index], strict=True):
        if row[policy] is None:
            continue
        change = changes[person['id'], deposit + row[policy]]
        for key in ('added', 'relieved'):
            local = sum(people[i]['home'] == person['home'] for _, i in change[key])
            counts[key] += local
            counts[key + '_trips'] += int(local > 0)
            counts[key + '_outside'] += len(change[key]) - local
    return counts


def paired(rows):
    """How the same owner's trip changes when reserves replace the ENV7 wage rule."""
    counts = Counter()
    for row in rows:
        old, new = row['household'], row['reserve']
        if old == new:
            counts['same'] += 1
        elif old is None:
            counts['opened'] += 1
        elif new is None:
            counts['lost'] += 1
        else:
            counts['earlier' if new < old else 'later'] += 1
    return {k: counts[k] for k in ('opened', 'lost', 'earlier', 'later', 'same')}


def sample(pops, offsets, sites, build, wide, references=None):
    trials = [population(p, offsets, build, wide) for p in pops]
    people = [person for p in pops for person in p['people']]
    windows = []
    for index, offset in enumerate(offsets):
        deposit = r.DEPOSIT_DAY + offset
        rows = [row for t in trials for row in t['windows'][index]]
        arms = r.compare(people, rows, sites)
        if references is not None:
            for key in ('personal', 'household'):
                if arms[key] != references[index]['arms'][key]:
                    raise ValueError('control differs from ENV7')
        for key in POLICIES:
            counts = Counter()
            for pop, trial in zip(pops, trials, strict=True):
                counts.update(exposure(pop['people'], trial, index, deposit, key))
            arms[key]['shortages'] = dict(counts)
        windows.append(dict(deposit_day=deposit, arms=arms, paired=paired(rows)))
    return dict(populations=trials, windows=windows)


def experiment(build, wide=0):
    raw = (build / 'env7' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV7:
        raise ValueError('expected the frozen ENV7 ledger')
    old = json.loads(raw)
    sites = r.placements(build)
    matched = sample(old['populations'], r.OFFSETS, sites, build, wide, old['windows'])
    extra = [dict(seed=s, people=r.calendar(s, build, wide)) for s in EXTRA_SEEDS]
    diagnostic = sample(extra, EXTRA_OFFSETS, sites, build, wide)
    return dict(source=ENV7, end_day=END, matched=matched, diagnostic=diagnostic)


def table(data):
    lines = ['Policy       first shift (1/2/3/4)    no trip    deep blocked    trips adding shortages    new days']
    for key, arm in data['matched']['windows'][0]['arms'].items():
        shifts = ' '.join(f'{n:4}' for n in arm['departures'])
        risk = arm['shortages']
        lines.append(f"{key:12} {shifts} {arm['no_trip']:11} {arm['whole']['deep']['left']:15}"
                     f" {risk['added_trips']:25} {risk['added']:11}")
    lines.append('Reserve by deposit day | no trip | trips adding shortages')
    for w in data['matched']['windows']:
        arm = w['arms']['reserve']
        lines.append(f"{w['deposit_day']:22} {arm['no_trip']:9} {arm['shortages']['added_trips']:25}")
    lines.append('Separate 64-seed check | policy | trips | trips adding shortages | new days | relieved days')
    for w in data['diagnostic']['windows']:
        for key, arm in w['arms'].items():
            risk = arm['shortages']
            lines.append(f"{w['deposit_day']:22} {key:10} {sum(arm['departures']):5}"
                         f" {risk['added_trips']:25} {risk['added']:10} {risk['relieved']:15}")
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else r.inputs.BUILD
    data = experiment(root)
    folder = root / 'env8'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(r.inputs.canonical(data) + '\n')
    print(table(data))
