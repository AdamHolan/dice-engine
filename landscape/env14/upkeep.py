"""ENV14. Can recent walks justify keeping a staffed crossing dry?"""
from collections import Counter
import ctypes as c
from pathlib import Path
import sys

LAND = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(LAND / 'env13'), str(LAND / 'env4')]
import shortcut as x
from shortcut import inputs, s, village
import drainage as d

ENV13 = '0aac35d5c4d5e1c7f88a07acb4437bd745fbe8a51d80f703fcc3d3eeb1fc5cac'
ENV4 = '9444c8c6fb29c295739bda697d553e5bf3bf2c12e5946fa69ba2c2f7bfa8b9c1'
POLICIES = ('neglect', 'maintain', 'three', 'one')
MEMORY = {'three': 3, 'one': 1}


def approve(policy, past, cost):
    if policy in MEMORY:
        n = MEMORY[policy]
        return len(past) >= n and sum(past[-n:]) > n*cost
    if policy not in POLICIES:
        raise ValueError('unknown policy')
    return policy == 'maintain'


def schedule(bowl, policy, observations):
    """Use the common open history only up to the first missed batch."""
    past, days = [], []
    held = 0
    for _ in range(d.INTERVALS):
        quote = d.wet_step(bowl, held, d.INFLOW_L, True)
        if quote['labor_s'] and not approve(policy, past, quote['labor_s']):
            water = d.wet_step(bowl, held, d.INFLOW_L, False)
        else:
            water = quote
        held = water['held_l']
        days.append(water)
        # The decision precedes today's trips. Once closed there are no
        # gallery savings to observe and further rescue is outside the rule.
        if water['closed']:
            break
        past.append(next(observations))
    while len(days) < d.INTERVALS:
        water = d.wet_step(bowl, held, d.INFLOW_L, False)
        if not water['closed']:
            raise ValueError('unexpected recovery')
        held = water['held_l']
        days.append(water)
    return days


def checked_trial(site, link):
    """Resolve every reachable wet edge set to an inspected ENV4 walk."""
    trial = site['trials'][0]
    if trial['limit_cm'] != 30 or site['seed'] != link['seed']:
        raise ValueError('wrong drainage inputs')
    for policy in ('neglect', 'maintain'):
        days = schedule(trial['basin'], policy, iter([0]*d.INTERVALS))
        for water, ref in zip(days, trial[policy]['log'], strict=True):
            if any(val != ref[key] for key, val in water.items()):
                raise ValueError('drainage differs from ENV4')
            travel = [leg['seconds'] for leg in ref['route']['trips']]
            if travel != link['road' if water['closed'] else 'gallery']:
                raise ValueError('inspected walk differs from ENV13')
            if policy == 'maintain' and water['closed']:
                raise ValueError('one batch cannot keep this link open')
    return trial


def extend(after):
    """Private eight-day copy with the original payroll and encounter history."""
    t = s.fork(after)
    t.days = t.p.day + d.INTERVALS
    for field in ('data', 'actions', 'cohort'):
        buf = getattr(after, field)
        setattr(t, field, type(buf).from_buffer_copy(buf))
    for field in ('history', 'meetings'):
        buf = getattr(after, field)
        longer = (buf._type_ * (t.p.n*t.days))()
        c.memmove(longer, buf, c.sizeof(buf))
        setattr(t, field, longer)
    return t


def replay(after, menus):
    """Store indices in ENV13's six slots per resident for every actual trip."""
    t = extend(after)
    trips = []
    for menu in menus:
        t.visits = menu
        today = [6*i for i, account in enumerate(t.accounts[3::4]) if not account & 255]
        t.step()
        today.extend(6*i+a for i, a in enumerate(t.actions) if a)
        trips.append(today)
    t.validate()
    return trips


def price(trips, seconds):
    return [sum(map(seconds.__getitem__, day)) for day in trips]


class Window:
    """Equal menu sequences from this one snapshot have identical native histories."""
    def __init__(self, after, access):
        self.after = after
        self.access = access
        self.histories = {}

    def walks(self, gallery, road, n):
        menus = [gallery]*n + [road]*(d.INTERVALS-n)
        key = (bytes(gallery), n, bytes(road)) if n < d.INTERVALS and bytes(gallery) != bytes(road) else (
            bytes(gallery), d.INTERVALS)
        if key not in self.histories:
            self.histories[key] = replay(self.after, menus)
        return self.histories[key]

    def compare(self, ref, link, trial):
        road, street = self.access.menu(link['road'], 0)
        gallery, cut = self.access.menu(link['gallery'], 0)
        via_road = [t for t, _ in road]
        via_cut = [t for t, _ in gallery]
        savings = [a-b for a, b in zip(via_road, via_cut, strict=True)]
        if min(savings) < 0:
            raise ValueError('reported access increased a route cost')

        # Until the first refusal, every rule observes the same trips as
        # maintenance. After refusal, replay the new native activity sequence.
        always = self.walks(cut, street, d.INTERVALS)
        observed = price(always, savings)
        if sum(gallery[j][1] for j in always[0]) != ref['legs']:
            raise ValueError('day one traffic differs from ENV13')
        states = {p: schedule(trial['basin'], p, iter(observed)) for p in POLICIES}
        closed = {tuple(w['closed']) for w in trial['neglect']['log']}
        if any(tuple(w['closed']) not in closed for days in states.values() for w in days):
            raise ValueError('unverified wet route')
        duration = {p: sum(not w['closed'] for w in days) for p, days in states.items()}
        first = duration['neglect']
        baseline = self.walks(cut, street, first)
        matched = price(baseline, savings)
        surface = price(baseline, via_road)
        policies = {}
        for policy, n in duration.items():
            cost = sum(w['labor_s'] for w in states[policy])
            fixed = sum(matched[first:n]) - cost
            # Both arms walk the same paths before the neglected route closes.
            # Beyond that date include even trips after the second closure.
            actual = -cost
            if n != first:
                trips = self.walks(cut, street, n)
                actual += sum(surface[first:])
                actual -= sum(price(trips[first:n], via_cut))
                actual -= sum(price(trips[n:], via_road))
            policies[policy] = dict(days=n, pump_s=cost, fixed_s=fixed, actual_s=actual)
        return dict(hill=link['seed'], needs_order=ref['needs_order'], observed_s=observed,
                    neglect_detour_s=matched, policies=policies)


def summarize(windows):
    results = {}
    for policy in POLICIES:
        counts = Counter()
        for w in windows:
            for case in w['cases']:
                run = case['policies'][policy]
                always = case['policies']['maintain']
                counts['cases'] += 1
                counts['open'] += run['days'] == d.INTERVALS
                counts['pumped'] += run['pump_s'] > 0
                counts['partial'] += run['pump_s'] > 0 and run['days'] < d.INTERVALS
                counts['order_open'] += case['needs_order'] and run['days'] == d.INTERVALS
                counts['pump_s'] += run['pump_s']
                for field in ('fixed', 'actual'):
                    gain = run[field+'_s']
                    counts[field+'_s'] += gain
                    counts[field+'_wins'] += gain > 0
                    counts[field+'_losses'] += gain < 0
                    counts[field+'_missed'] += always[field+'_s'] > 0 and run['days'] < d.INTERVALS
        results[policy] = counts
    return results


def experiment(build, wide=0):
    traffic = s.load(build, 'env13', ENV13)
    staff = s.load(build, 'env12', x.ENV12)
    sites = {h['seed']: h for h in s.load(build, 'env4', ENV4)['sites']}
    links = {h['seed']: h for h in traffic['links']}
    trials = {i: checked_trial(sites[i], link) for i, link in links.items()}
    samples = {}
    for name, sample in traffic['samples'].items():
        samples[name] = {}
        for layout, group in sample.items():
            source = [r for r in staff['samples'][name]['rows'] if r['layout'] == layout]
            windows = []
            for row, ref in zip(source, group['windows'], strict=True):
                if (row['seed'], row['first']) != (ref['seed'], ref['first']):
                    raise ValueError('different population window')
                if row['first'] == 1:
                    v = village.Village(row['seed'], layout == 'bridge', build, wide, days=s.DAYS)
                    access = x.Access(v)
                window = Window(x.history(v, row), access)
                cases = [window.compare(r, links[r['hill']], trials[r['hill']]) for r in ref['0']]
                windows.append(dict(seed=row['seed'], first=row['first'], cases=cases))
                if v.t.p.day == s.DAYS:
                    v.t.validate()
            totals = summarize(windows)
            if totals['maintain']['open'] != group['totals']['0']['open']:
                raise ValueError('unexpected opening count')
            samples[name][layout] = dict(totals=totals, windows=windows)
    return dict(traffic=ENV13, drainage=ENV4, staffing=x.ENV12, samples=samples)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    report = experiment(root)
    folder = root / 'env14'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(report) + '\n')
    print('sample     map       policy     open pumped partial     pump s    fixed s   actual s')
    for name, sample in report['samples'].items():
        for layout, group in sample.items():
            for p, t in group['totals'].items():
                print(f"{name:10} {layout:9} {p:9} {t['open']:5} {t['pumped']:6} {t['partial']:7}"
                      f" {t['pump_s']:10} {t['fixed_s']:10} {t['actual_s']:10}")
