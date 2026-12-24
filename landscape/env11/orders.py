"""ENV11. Can a bridge change the date of a communal kitchen's clay order?"""
from collections import Counter
from hashlib import sha256
from itertools import islice
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'population'), str(ROOT / 'landscape' / 'env3')]
import village
import survey
from survey import inputs, kiln

ENV3 = 'a30126d00441dc513f119bab7fe41e2aed35720e5b0f1546f628a8c1c826947b'
SAMPLES = {'original': (0, 1, 2, 3, 4, 42), 'additional': range(100, 164)}
DAYS = 60
LAST_NOTICE = kiln.DAYS - kiln.DURATION
THRESHOLDS = (48, 24, 96)  # C1 carts, or the equivalent number of unrounded diners
NORTH, SOUTH = 3, 5


def kitchens(seed, bridge, build, wide=0):
    """Capture the two supper venues from C1's native daily decisions."""
    v = village.Village(seed, bridge, build, wide, days=DAYS)
    # Within C1, access costs can change even when the assigned kitchen
    # and fee recipient stay the same. Pin those non-cost inputs separately.
    binding = inputs.canonical([v.homes, v.job, v.work, v.venue, v.t.visits[1::3]])
    trace = sha256()
    days = []
    for _ in range(DAYS):
        v.t.step()
        trace.update(bytes(v.t.actions))
        seats = Counter(v.venue[i][a-1] for i, a in enumerate(v.t.actions) if a)
        days.append([seats[NORTH], seats[SOUTH]])
    v.t.validate()
    return dict(attendance=days, trace=trace.hexdigest(),
                binding=sha256(binding.encode()).hexdigest())


def notice(evenings, threshold, *, rounded=True):
    """Order at most once. Today's diners can first affect tomorrow's work."""
    count = 0
    for day, diners in enumerate(islice(evenings, LAST_NOTICE - 1), 2):
        # Keep both rules in units of diners. Each C1 cart holds up to eight.
        count += sum(8*((n+7)//8) if rounded else n for n in diners)
        if count >= 8 * threshold:
            return day
    return None


def timings(row, build):
    """Replay every admissible notice on one of the original comparable hills."""
    terrain = inputs.make_site(row['seed'], build)
    land = kiln.surface.generate(terrain, build)
    parts = kiln.workings.generate(terrain, build)
    inputs.validate_part(terrain, land, 'surface')
    inputs.validate_histories(terrain, parts)
    digest = sha256(inputs.canonical([land, parts]).encode()).hexdigest()
    if digest != row['digest'] or terrain['id'] != row['site']:
        raise ValueError('hill differs from ENV3')
    site = dict(surface=land, working=parts['working'], abandoned=parts['abandoned'])
    controls = {day: row['runs'][name] for name, day in kiln.STARTS.items()}
    runs = {}
    for day in (None, *range(2, LAST_NOTICE + 1)):
        run = survey.history(site, day, build)
        if day in controls and run != controls[day]:
            raise ValueError('control differs from ENV3')
        edge = site['abandoned']['block']['edge']
        used = all(edge in leg['legs'] for leg in run['final_route']['trips'])
        if used != bool(run['cleared_day']):
            raise ValueError('unexpected final route')
        runs[str(day) if day else 'none'] = dict(
            opened=run['cleared_day'], gain_s=run['gain_s'], post=run['post_order_loads'],
            yard_s=run['totals']['yard_s'], paid=run['paid_day'])
    return dict(seed=row['seed'], site=row['site'], saving_s=row['saving_s'], runs=runs)


def hills(build):
    raw = (build / 'env3' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV3:
        raise ValueError('expected the frozen ENV3 ledger')
    eligible, excluded = [], []
    for row in json.loads(raw)['rows']:
        if 'runs' in row:
            eligible.append(timings(row, build))
        else:
            excluded.append(dict(seed=row['seed'], reason=row['outcome']))
    return eligible, excluded


def schedule(pop, threshold, rounded):
    for offset in range(0, DAYS, kiln.DAYS):
        a, b = (notice(source['attendance'][offset:], threshold, rounded=rounded)
                for source in (pop['original'], pop['bridge']))
        yield dict(seed=pop['seed'], first=offset+1, original=a, bridge=b)


def compare(pops, sites, threshold, rounded):
    pairs = [pair for pop in pops for pair in schedule(pop, threshold, rounded)]
    original = bridge = 0
    both = both_none = unmatched = earlier = later = 0
    opened, closed = Counter(), Counter()
    yard = 0
    for pair in pairs:
        a, b = pair['original'], pair['bridge']
        if a is None or b is None:
            if a == b:
                both_none += 1
            else:
                unmatched += 1
            continue
        both += 1
        earlier += b < a
        later += b > a
        for site in sites:
            old, new = (site['runs'][str(day)] for day in (a, b))
            seed = site['seed']
            original += bool(old['opened'])
            bridge += bool(new['opened'])
            if bool(old['opened']) != bool(new['opened']):
                (opened if new['opened'] else closed)[seed] += 1
            yard += new['yard_s'] - old['yard_s']
    return dict(carts=threshold, rounded=rounded, pairs=pairs, both=both, neither=both_none,
                unmatched=unmatched, earlier=earlier, later=later, comparisons=both*len(sites),
                standing_open=both*sum(bool(s['runs']['none']['opened']) for s in sites),
                original_open=original, bridge_open=bridge,
                gained=opened, lost=closed, yard_delta_s=yard)


def sweep(pops, sites, rounded):
    """Test proximity to a decision boundary without selecting a new main rule."""
    opened = {day: {s['seed'] for s in sites if s['runs'][str(day)]['opened']}
              for day in range(2, LAST_NOTICE + 1)}
    results = []
    for n in range(min(THRESHOLDS), max(THRESHOLDS) + 1):
        phases = {k: Counter(both=0, moved=0, changed=0, gained=0, lost=0)
                  for k in ('first', 'later')}
        for pop in pops:
            for pair in schedule(pop, n, rounded):
                a, b = pair['original'], pair['bridge']
                if a is None or b is None:
                    continue
                phase = phases['first' if pair['first'] == 1 else 'later']
                phase['both'] += 1
                if a != b:
                    phase['moved'] += 1
                    phase['changed'] += opened[a] != opened[b]
                    phase['gained'] += len(opened[b] - opened[a])
                    phase['lost'] += len(opened[a] - opened[b])
        results.append(dict(carts=n, **phases))
    return results


def experiment(build, wide=0):
    sites, excluded = hills(build)
    samples = {}
    for name, seeds in SAMPLES.items():
        pops = [dict(seed=seed, original=kitchens(seed, False, build, wide),
                     bridge=kitchens(seed, True, build, wide)) for seed in seeds]
        if any(v['original']['binding'] != v['bridge']['binding'] for v in pops):
            raise ValueError('different homes, workplaces, venues or fee recipients')
        trials = [compare(pops, sites, threshold, rounded)
                  for rounded in (True, False) for threshold in THRESHOLDS]
        samples[name] = dict(villages=pops, trials=trials,
                             sweep=dict(carts=sweep(pops, sites, True), meals=sweep(pops, sites, False)))
    return dict(source=ENV3, hills=sites, excluded=excluded, samples=samples,
                village_days=DAYS, residents=village.N, last_notice=LAST_NOTICE)


def table(data):
    counts = [sum(bool(s['runs'][key]['opened']) for s in data['hills'])
              for key in ['none'] + [str(day) for day in range(2, LAST_NOTICE+1)]]
    lines = [f"Day 12 openings out of {len(data['hills'])} hills | standing only {counts[0]}"
             f" | orders on days 2–{LAST_NOTICE} {counts[1:]}",
             'Only pairs with two orders contribute to the route and labor comparisons.',
             'sample       trigger      both  neither  unmatched   earlier/later   gained/lost   yard delta s']
    for name, sample in data['samples'].items():
        for t in sample['trials']:
            rule = f"{t['carts']} carts" if t['rounded'] else f"{8*t['carts']} meals"
            timing = f"{t['earlier']}/{t['later']}"
            changes = f"{sum(t['gained'].values())}/{sum(t['lost'].values())}"
            lines.append(f"{name:12} {rule:10} {t['both']:6} {t['neither']:8} {t['unmatched']:10}"
                         f" {timing:>15} {changes:>13} {t['yard_delta_s']:14}")
    lines.append('Allowances changing at least one route | all windows | after the first')
    for name, sample in data['samples'].items():
        for rule, rows in sample['sweep'].items():
            later = sum(bool(x['later']['changed']) for x in rows)
            any_change = sum(bool(x['first']['changed'] or x['later']['changed']) for x in rows)
            lines.append(f"{name:12} {rule:8} {any_change:19}/{len(rows)} {later:13}/{len(rows)}")
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env11'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print(table(data))
