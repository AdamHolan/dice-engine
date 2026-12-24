"""Follow the ENV2 porter across the full aligned ENV1 sample."""
from collections import Counter
from hashlib import sha256
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env2'))
import kiln
from kiln import inputs
import experiment as env1


def walks(case, phase):
    # ENV1's inspected walker queried in both directions. Keep absent legs null.
    return [a['chosen']['seconds'] for a in case['phases'][phase]['answers'][::3]]


def history(site, start, build):
    run = kiln.run(site, start, build)
    never = kiln.run(site, start, build, force_day=0)
    # ENV2 has one permanent clearance and an immediate fresh survey.
    # Verify the chosen route traverses the obstruction, in case the road still wins.
    edge = site['abandoned']['block']['edge']
    uses = any(edge in leg['legs'] for leg in run['final_route']['trips'])
    end = start + kiln.DURATION - 1 if start else None
    post = None
    if end is not None:
        post = sum(day['standing'] + day['order'] for day in run['days']
                   if uses and day['day'] > end and day['action'] in ('clear', 'open'))
    gain = 0
    paid = None
    for actual, baseline in zip(run['days'], never['days'], strict=True):
        gain += actual['yard_s'] - baseline['yard_s']
        if paid is None and gain > 0:
            paid = actual['day']
    run.update(never=never['totals'], gain_s=gain, paid_day=paid, post_order_loads=post)
    return run


def evaluate(case, build):
    seed = case['seed']
    row = dict(seed=seed, site=case['site'], rejection=case['rejection'])
    if case['rejection']:
        return dict(row, outcome='no ridge')

    land, parts = case['surface'], case['histories']
    digest = sha256(inputs.canonical([land, parts]).encode()).hexdigest()
    if seed in kiln.PINS and digest != kiln.PINS[seed]:
        raise ValueError(f'ENV2 input changed at seed {seed}')
    before, restored = walks(case, 'blocked'), walks(case, 'working')
    row.update(digest=digest, blocked_s=before, restored_s=restored,
               gallery_s=[leg['seconds'] for leg in case['cut']])
    if None not in restored:
        row['restored_peak_s'] = (1 + kiln.EXTRA) * (sum(restored) + kiln.HANDLING_S)
    if None in before:
        return dict(row, outcome='no crossing' if None in restored else 'first crossing')

    peak = (1 + kiln.EXTRA) * (sum(before) + kiln.HANDLING_S)
    row.update(road_peak_s=peak, saving_s=sum(before) - sum(restored))
    if peak > kiln.SHIFT_S:
        return dict(row, outcome='road over budget')

    site = dict(surface=land, working=parts['working'], abandoned=parts['abandoned'])
    runs = {name: history(site, start, build) for name, start in kiln.STARTS.items()}
    opened = tuple(name for name, run in runs.items() if run['cleared_day'])
    if len(opened) == len(runs):
        outcome = 'always'
    elif opened:
        outcome = ' + '.join(opened) + ' only'
    elif any(d['action'] == 'defer' for run in runs.values() for d in run['days']):
        outcome = 'deferred'
    else:
        outcome = 'never'
    return dict(row, outcome=outcome, runs=runs)


def survey(build):
    rows = [evaluate(env1.evaluate(inputs.make_site(s, build), build), build)
            for s in inputs.SEEDS]
    return dict(rows=rows, counts=dict(Counter(r['outcome'] for r in rows)),
                turn_cost=2000, days=kiln.DAYS, shift_s=kiln.SHIFT_S,
                starts=kiln.STARTS, extra_daily=kiln.EXTRA, duration=kiln.DURATION,
                handling_s=kiln.HANDLING_S, clearance_s=kiln.CLEAR_S)


def table(data):
    rows = data['rows']
    compared = [r for r in rows if 'runs' in r]
    lines = [f"{len(rows)} seeds | {len(compared)} matched comparisons"]
    for name, count in sorted(data['counts'].items()):
        seeds = ', '.join(str(r['seed']) for r in rows if r['outcome'] == name)
        lines.append(f'{name:>18} {count:3}   {seeds}')
    lines.extend(['', 'Faster routes only. Gains are yard seconds vs never clearing.',
                  'Post counts gallery loads after expiry. Paid is the first day ahead with early notice.',
                  'seed   saved/load   no order    early     late   post early/late   paid'])
    for row in compared:
        runs = row['runs']
        if row['saving_s'] > 0:
            paid = runs['early']['paid_day'] or '-'
            lines.append(f"{row['seed']:4} {row['saving_s']:12} {runs['none']['gain_s']:10} "
                         f"{runs['early']['gain_s']:8} {runs['late']['gain_s']:8} "
                         f"{runs['early']['post_order_loads']:8}/{runs['late']['post_order_loads']} {paid:>11}")
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    data = survey(root)
    folder = root / 'env3'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print(table(data))
