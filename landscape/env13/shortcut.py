"""ENV13. Who uses a staffed crossing on the day after the kiln contract?"""
from collections import Counter
from hashlib import sha256
import ctypes as c
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env12'))
import staffing as s
from staffing import inputs, kiln, village

ENV12 = '191cc6d1714af1588f293da550665c80dd3c22e275a8620af6289abd60c4e7c6'
WEST, EAST = (6*village.W + x for x in (5, 11))
APPROACHES = (0, 30)  # seconds per end, in addition to ENV1's own walks


def evidence(row, build):
    """One porter reports to the public. Also query an uninformed resident."""
    terrain = inputs.make_site(row['seed'], build)
    land = kiln.surface.generate(terrain, build)
    parts = kiln.workings.generate(terrain, build)
    if sha256(inputs.canonical([land, parts]).encode()).hexdigest() != row['digest']:
        raise ValueError('hill differs from ENV3')
    inputs.validate_part(terrain, land, 'surface')
    inputs.validate_histories(terrain, parts)
    part = parts['abandoned']
    block = part['block']
    queries = [dict(q, actor=a) for a in ('public', 'uninformed') for q in kiln.QUERIES]
    events = [kiln.inspect(part)]
    before = kiln.travel.compare(land, part, events, queries, build)
    events.extend([dict(id='move', at_s=kiln.CLEAR_S, kind='clear', block=block['id']),
                   kiln.inspect(part, kiln.CLEAR_S)])
    events.append({'id': 'post', 'at_s': kiln.CLEAR_S, 'kind': 'report', 'actor': 'public',
                   'from': 'porter', 'edges': events[-1]['edges']})
    after = kiln.travel.compare(land, part, events, queries, build)
    for i, answer in enumerate(after):
        d = i % 2
        expected = row['restored_s' if i < 2 else 'blocked_s'][d]
        if (before[i]['chosen']['seconds'] != row['blocked_s'][d] or
                answer['chosen']['seconds'] != expected or
                answer['possible']['seconds'] != row['restored_s'][d] or
                (block['edge'] in answer['chosen']['legs']) != (i < 2)):
            raise ValueError('unexpected choice after clearance or report')
    return dict(seed=row['seed'], road=row['blocked_s'], gallery=row['restored_s'])


def opened(sites, row):
    staff = tuple(i is not None for i in row['relief']['shifts'])
    for site in sites:
        day = s.route(site['road'], site['restored'], row['notice'], staff)['opened']
        if day:
            # Every shift still has a standing delivery without the order.
            first = staff.index(True) + 1
            standing = kiln.decide(kiln.DAYS-first+1, 1, site['road']-site['restored'],
                                   site['restored'], kiln.SHIFT_S)
            yield site['seed'], day, standing != 'clear'


def follow_up(after, visits):
    """Advance a private copy of the staffed history by exactly one day."""
    t = s.fork(after)
    t.days = after.p.day + 1
    t.visits = visits
    for field in ('data', 'actions', 'cohort'):
        buf = getattr(after, field)
        setattr(t, field, type(buf).from_buffer_copy(buf))
    for field in ('history', 'meetings'):
        buf = getattr(after, field)
        longer = (buf._type_ * (t.p.n*t.days))()
        c.memmove(longer, buf, c.sizeof(buf))
        setattr(t, field, longer)
    t.step()
    t.validate()
    return bytes(t.actions)


def history(v, row):
    """The main village clock stays untreated. Recreate one ENV12 relief copy."""
    workers = s.roster(v)
    if row['first'] != v.t.p.day+1 or workers != row['workers']:
        raise ValueError('incorrect window or roster')
    t = s.branch(v.t)
    control = s.calendar(v.t, workers, ())
    result = s.calendar(t, workers, s.ROSTERS['relief'])
    t.validate()
    ref = row['relief']
    if (any(result[k] != ref[k] for k in ('away', 'shifts', 'displaced')) or
            control['earned'] - result['earned'] != ref['earned_loss'] or
            sum(result['short']) - sum(control['short']) != ref['short_delta']):
        raise ValueError('staffing differs from ENV12')
    return t


def options(walk, a, b):
    """A shortest walk uses a new positive-cost connection at most once."""
    return (walk.cost(a, b), walk.cost(a, WEST) + walk.cost(EAST, b),
            walk.cost(a, EAST) + walk.cost(WEST, b))


def trip(paths, link, approach):
    """C1 streets are symmetric. Reversing the walk swaps the two approaches."""
    direct, eastbound, westbound = paths
    out, back = link
    extra = 2*approach
    a = min(direct, eastbound + out + extra, westbound + back + extra)
    b = min(direct, westbound + out + extra, eastbound + back + extra)
    return a+b, (a < direct) + (b < direct)


class Access:
    """Slot zero is the workplace. Slots 1..5 keep the native activity order."""
    def __init__(self, v):
        self.visits = v.t.visits
        self.paths = []
        self.index = []
        pairs = {}
        for i, job in enumerate(v.job):
            home = v.homes[i//4]
            for dest in [job] + [v.work[j] for j in v.venue[i]]:
                pair = home, dest
                if pair not in pairs:
                    pairs[pair] = len(self.paths)
                    self.paths.append(options(v.walk, home, dest))
                self.index.append(pairs[pair])
        self.cache = {}

    def menu(self, link, approach):
        key = tuple(link), approach
        if key not in self.cache:
            trips = [trip(p, link, approach) for p in self.paths]
            table = [trips[j] for j in self.index]
            visits = type(self.visits).from_buffer_copy(self.visits)
            # C1's score uses one unit per four minutes of round-trip walking.
            visits[::3] = [seconds*10000//240 for j, (seconds, _) in enumerate(table) if j%6]
            self.cache[key] = table, visits
        return self.cache[key]


def measure(present, before, after, road, gallery, porters):
    """Reprice the same trips, then separately count what residents actually chose."""
    porter_users = 0
    fixed = actual = users = legs = single = commutes = visits = 0
    added = dropped = switched = changed_users = former_road = 0
    for i, (work, old, new) in enumerate(zip(present, before, after, strict=True)):
        j = 6*i
        used = False
        if work:
            seconds, n = gallery[j]
            fixed += road[j][0] - seconds
            actual += road[j][0] - seconds
            if n:
                commutes += 1
                legs += n
                single += n == 1
                former_road += road[j][1]
                used = True
        if old:
            fixed += road[j+old][0] - gallery[j+old][0]
            actual += road[j+old][0]
        if new:
            seconds, n = gallery[j+new]
            actual -= seconds
            if n:
                visits += 1
                legs += n
                single += n == 1
                former_road += road[j+new][1]
                used = True
        if old != new:
            added += not old
            dropped += not new
            switched += bool(old and new)
            changed_users += bool(new and gallery[j+new][1])
        users += used
        porter_users += used and i in porters
    return dict(used=int(users > 0), users=users, porter_users=porter_users,
                legs=legs, single=single,
                commutes=commutes, visits=visits, road_legs=former_road,
                fixed_saved_s=fixed, actual_saved_s=actual, added=added, dropped=dropped,
                switched=switched, changed_users=changed_users, more_walking=int(actual < 0))


def compare(t, access, hills, approach, porters):
    present = [s.available(t, i) for i in range(t.p.n)]
    # Identical cost menus give identical actions from this same native snapshot.
    actions = {}

    def choices(visits):
        key = bytes(visits)
        if key not in actions:
            actions[key] = follow_up(t, visits)
        return actions[key]

    rows = []
    for hill, day, needs_order in hills:
        road, original = access.menu(hill['road'], approach)
        gallery, informed = access.menu(hill['gallery'], approach)
        result = measure(present, choices(original), choices(informed), road, gallery, porters)
        rows.append(dict(hill=hill['seed'], opened=day, needs_order=needs_order, **result))
    return rows


def summarize(windows, approach, nsites):
    rows = [r for window in windows for r in window[str(approach)]]
    counts = Counter(windows=len(windows), comparisons=len(windows)*nsites,
                     open=len(rows), residents=len(rows)*village.N)
    for row in rows:
        counts.update({k: v for k, v in row.items() if k not in ('hill', 'opened')})
        if row['needs_order']:
            counts['order_used'] += row['used']
            counts['order_users'] += row['users']
            counts['order_porters'] += row['porter_users']
    return counts


def experiment(build, wide=0):
    staffing = s.load(build, 'env12', ENV12)
    survey = s.load(build, 'env3', s.ENV3)
    hills = {r['seed']: r for r in survey['rows'] if 'runs' in r}
    sites = staffing['sites']
    links = {}
    samples = {}
    for name, seeds in s.SAMPLES.items():
        source = staffing['samples'][name]
        samples[name] = {}
        for layout in ('original', 'bridge'):
            windows = []
            for seed in seeds:
                v = village.Village(seed, layout == 'bridge', build, wide, days=s.DAYS)
                access = Access(v)
                for row in source['rows']:
                    if row['seed'] != seed or row['layout'] != layout:
                        continue
                    t = history(v, row)
                    active = []
                    porters = set(row['relief']['shifts']) - {None}
                    for h, day, needs_order in opened(sites, row):
                        if h not in links:
                            links[h] = evidence(hills[h], build)
                        active.append((links[h], day, needs_order))
                    window = dict(seed=seed, first=row['first'])
                    for extra in APPROACHES:
                        window[str(extra)] = compare(t, access, active, extra, porters)
                    windows.append(window)
                v.t.validate()
            totals = {str(a): summarize(windows, a, len(sites)) for a in APPROACHES}
            ref = source['totals'][layout]['relief']
            if any(t[k] != ref[k] for t in totals.values() for k in ('windows', 'comparisons', 'open')):
                raise ValueError('openings differ from ENV12')
            samples[name][layout] = dict(totals=totals, windows=windows)
    return dict(staffing=ENV12, survey=s.ENV3, excluded=staffing['excluded'],
                frontages=[WEST, EAST], links=list(links.values()), samples=samples)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env13'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print('sample      layout    extra/end   open   used   users   legs  work  visits changes  fixed s  actual s')
    for name, sample in data['samples'].items():
        for layout, group in sample.items():
            for extra, t in group['totals'].items():
                changes = t['added'] + t['dropped'] + t['switched']
                print(f"{name:11} {layout:9} {extra:9} {t['open']:6} {t['used']:6} {t['users']:7}"
                      f" {t['legs']:6} {t['commutes']:5} {t['visits']:7} {changes:7}"
                      f" {t['fixed_saved_s']:8} {t['actual_saved_s']:9}")
