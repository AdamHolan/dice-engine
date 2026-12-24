"""ENV7. Which shift can a cache owner give up? Offline E7b / ENV6 comparison."""
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'population'), str(ROOT / 'landscape' / 'env1')]
from resilience import Economy
import inputs

ENV6 = '51accc6e8abbd29bc08c63fb701e32e8c9ab0b8a99a9c289ba0d584f761aa71c'
SEEDS = (0, 1, 2, 3, 4, 42)
N = 128
DEPOSIT_DAY = 32
DEPOSIT_STEP = 4
SHIFTS = range(1, 5)
OFFSETS = range(7)
PLACES = ('high', 'deep', 'surface')


def calendar(seed, build, wide=0):
    """Read tomorrow's commitments at close of day, before the next payroll."""
    trial = Economy(N, seed, 'late', build=build, wide=wide)
    p = trial.p
    stride = p.size // 4
    people = [dict(id=i, home=p.data[i*stride], wage=p.data[i*stride+2], away=[])
              for i in range(N)]
    for _ in range(DEPOSIT_DAY):
        trial.step()
    for _ in range(max(OFFSETS) + len(SHIFTS)):
        before = p.data[3::stride]
        away = [action == 2 for action in trial.t.state[4::10]]
        trial.step()
        trial.validate()
        for person, busy, old, new in zip(people, away, before, p.data[3::stride], strict=True):
            if new - old != (0 if busy else person['wage']):
                raise ValueError('commitment and native earnings disagree')
            person['away'].append(busy)
    return people


def first_shift(owner, peers, offset, floor=0, *, assume_peers_present=False):
    """One attempt. Decide from the current roster alone, with no water input."""
    required = floor * (1 + len(peers))
    for shift in SHIFTS:
        day = offset + shift - 1
        if owner['away'][day]:
            continue
        available = sum(p['wage'] for p in peers if assume_peers_present or not p['away'][day])
        if available >= required:
            return shift
    return None


def households(people):
    homes = defaultdict(list)
    for person in people:
        homes[person['home']].append(person)
    return homes


def departures(people, offset):
    homes = households(people)
    for owner in people:
        peers = [p for p in homes[owner['home']] if p['id'] != owner['id']]
        yield dict(immediate=1, personal=first_shift(owner, peers, offset),
                   household=first_shift(owner, peers, offset, 8),
                   full_peers=first_shift(owner, peers, offset, 8, assume_peers_present=True),
                   floor7=first_shift(owner, peers, offset, 7),
                   floor9=first_shift(owner, peers, offset, 9))


def diagnose(people, trips):
    """Separate fixed wage exclusions from blocked days and count distinct homes."""
    by_id = {p['id']: t for p, t in zip(people, trips, strict=True)}
    for home, members in households(people).items():
        total = sum(p['wage'] for p in members)
        eligible = [by_id[p['id']] for p in members if total - p['wage'] >= 8 * len(members)]
        yield dict(home=home, below_floor=len(members) - len(eligible),
                   schedule_only=sum(t['household'] is None for t in eligible),
                   fourth_shift=sum(t['household'] == 4 for t in eligible))


def placements(build):
    raw = (build / 'env6' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV6:
        raise ValueError('expected the frozen ENV6 ledger')
    sites = {}
    for site in json.loads(raw)['sites']:
        trial, = (t for t in site['trials'] if (t['limit_cm'], t['length_cm']) == (30, 50))
        if trial['status'] == 'placed':
            if trial['deposited_at'] != DEPOSIT_STEP:
                raise ValueError('different deposit interval')
            sites[str(site['seed'])] = trial['cases']
    return sites


def recoveries(counts, sites, place, method):
    """Cross independent owner copies with each site at the chosen visit time."""
    totals = dict(dry=0, wet=0, left=0, no_trip=counts[None] * len(sites))
    for cases in sites.values():
        for option in cases[place]['options']:
            shift = option['step'] - DEPOSIT_STEP
            totals[option[method]] += counts[shift]
    return totals


def compare(people, trips, sites):
    result = {}
    for arm in trips[0]:
        counts = Counter(t[arm] for t in trips)
        wages = sum(p['wage'] for p, t in zip(people, trips, strict=True) if t[arm] is not None)
        result[arm] = dict(
            departures=[counts[i] for i in SHIFTS], no_trip=counts[None],
            foregone=None if arm == 'immediate' else wages,
            whole={k: recoveries(counts, sites, k, 'outcome') for k in PLACES},
            pull={k: recoveries(counts, sites, k, 'pull') for k in PLACES})
    return result


def experiment(build, wide=0):
    sites = placements(build)
    populations = []
    for seed in SEEDS:
        people = calendar(seed, build, wide)
        trips = list(departures(people, 0))
        populations.append(dict(seed=seed, people=people, trips=trips, homes=list(diagnose(people, trips)),
                                primary=compare(people, trips, sites)))
    everyone = [p for pop in populations for p in pop['people']]
    windows = []
    for offset in OFFSETS:
        # Household IDs are local to one population.
        trips = [trip for pop in populations for trip in
                 (departures(pop['people'], offset) if offset else pop['trips'])]
        windows.append(dict(deposit_day=DEPOSIT_DAY + offset, arms=compare(everyone, trips, sites)))
    return dict(source=ENV6, sites=list(sites), economy='late', first_shift_day=DEPOSIT_DAY + 1,
                populations=populations, windows=windows)


def table(data):
    lines = ['Alternative owners | first available shift | no trip | wages forgone | whole left (high/deep)']
    for name, arm in data['windows'][0]['arms'].items():
        counts = ' '.join(f'{n:4}' for n in arm['departures'])
        wages = arm['foregone'] if arm['foregone'] is not None else '-'
        high, deep = (arm['whole'][k]['left'] for k in ('high', 'deep'))
        lines.append(f"{name:18}   {counts}   {arm['no_trip']:7}   {wages:13}   {high:5}/{deep}")
    homes = [h for pop in data['populations'] for h in pop['homes']]
    for key, label in [('below_floor', 'Below wage floor'), ('schedule_only', 'No opening'),
                       ('fourth_shift', 'Fourth shift')]:
        lines.append(f"{label} at day 32 deposit | {sum(h[key] for h in homes)} owners "
                     f"in {sum(h[key] > 0 for h in homes)} homes")
    lines.append('Household rule by deposit day | first shift | fourth shift | no trip')
    for window in data['windows']:
        arm = window['arms']['household']
        a, _, _, b = arm['departures']
        lines.append(f"{window['deposit_day']:29}   {a:11}   {b:12}   {arm['no_trip']:7}")
    return '\n'.join(lines)


if __name__ == '__main__':
    build = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    data = experiment(build)
    folder = build / 'env7'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print(table(data))
