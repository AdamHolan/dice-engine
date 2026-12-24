"""ENV2. A temporary order on two fixed, abandoned ENV1 workings."""
from hashlib import sha256
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env1'))
import inputs
import surface
import travel
import workings

# Full ENV1 surface and histories, including the site ID derived from terrain and clay.
PINS = {
    3: 'cd3780d194cbcf52eb74dbee2958dc87fc89f1436b31f06ae0900e2cdabdb84d',
    24: '7cd93c0537159c402ef57e90411a18fed4ef2675fff20c2bf8e24c20b313be00',
}
STARTS = {'none': None, 'early': 2, 'late': 9}
DAYS, SHIFT_S = 12, 7200
EXTRA, DURATION = 2, 3
CLEAR_S, HANDLING_S = 3600, 120
QUERIES = [dict(actor='porter', mode='foot', start=a, end=b)
           for a, b in [('yard', 'pit'), ('pit', 'yard')]]


def site_input(seed, build):
    site = inputs.make_site(seed, build)
    land = surface.generate(site, build)
    histories = workings.generate(site, build)
    inputs.validate_part(site, land, 'surface')
    inputs.validate_histories(site, histories)
    digest = sha256(inputs.canonical([land, histories]).encode()).hexdigest()
    if digest != PINS[seed]:
        raise ValueError(f'ENV1 inputs changed at seed {seed}')
    return dict(seed=seed, digest=digest, surface=land, working=histories['working'],
                abandoned=histories['abandoned'])


def inspect(part, at_s=0):
    return dict(id=f'survey-{at_s}', at_s=at_s, kind='inspect', actor='porter',
                edges=[edge['id'] for edge in part['edges']])


def journey(site, history, events, build):
    answers = travel.compare(site['surface'], site[history], events, QUERIES, build)
    legs = [answer['chosen'] for answer in answers]
    if any(leg['seconds'] is None for leg in legs):
        raise ValueError('both directed walks required')
    return dict(trips=legs, walk_s=sum(leg['seconds'] for leg in legs))


def decide(committed, due, saving_s, restored_load_s, shift_s):
    """One standing delivery daily. Even the busiest day fits on the road."""
    if saving_s <= 0 or committed * saving_s <= CLEAR_S:
        return 'keep'
    if CLEAR_S + due * restored_load_s > shift_s:
        return 'defer'
    return 'clear'


def run(site, start, build, *, force_day=None, shift_s=SHIFT_S):
    # A prior survey supplies a quote only. Start with new evidence after abandonment.
    part = site['abandoned']
    quote = journey(site, 'working', [inspect(site['working'])], build)
    events = [inspect(part)]
    route = journey(site, 'abandoned', events, build)
    saving = route['walk_s'] - quote['walk_s']
    if (1 + EXTRA) * (route['walk_s'] + HANDLING_S) > shift_s:
        raise ValueError('standing and peak deliveries must fit without clearance')
    if start is not None and not 1 <= start <= DAYS - DURATION:
        raise ValueError('reserve at least one post-order day')
    # External controls intervene on a fixed day (zero means never).
    if force_day is not None and not 0 <= force_day <= DAYS:
        raise ValueError('invalid intervention day')

    cleared = None
    remaining = 0
    days = []
    for day in range(1, DAYS + 1):
        # The calendar releases the whole order once. No schedule reaches decide().
        if day == start:
            remaining = DURATION
        extra = EXTRA if remaining else 0
        committed = DAYS - day + 1 + remaining * EXTRA
        action = 'open' if cleared else 'keep'
        if not cleared and force_day is None:
            action = decide(committed, 1 + extra, saving, quote['walk_s'] + HANDLING_S, shift_s)
        elif day == force_day:
            action = 'clear'
        if action == 'clear':
            cleared = day
            when = (day - 1) * 86400 + CLEAR_S
            events.extend([dict(id='move', at_s=when, kind='clear', block=part['block']['id']),
                           inspect(part, when)])
            route = journey(site, 'abandoned', events, build)
        walk = (1 + extra) * route['walk_s']
        handle = (1 + extra) * HANDLING_S
        work = CLEAR_S if action == 'clear' else 0
        yard = shift_s - work - walk - handle
        if yard < 0:
            raise ValueError('insufficient labor for promised deliveries')
        days.append(dict(day=day, committed=committed, action=action, standing=1, order=extra,
                         walk_s=walk, handling_s=handle, clearance_s=work, yard_s=yard))
        if remaining:
            remaining -= 1

    totals = {k: sum(row[k] for row in days)
              for k in ('standing', 'order', 'walk_s', 'handling_s', 'clearance_s', 'yard_s')}
    return dict(days=days, events=events, totals=totals, cleared_day=cleared,
                staging_left=cleared is None, final_route=route)


def compare(site, build):
    cases = {}
    for name, start in STARTS.items():
        result = run(site, start, build)
        result['never'] = run(site, start, build, force_day=0)['totals']
        result['immediate'] = run(site, start, build, force_day=start or 1)['totals']
        cases[name] = result
    return cases


def experiment(build):
    sites = []
    for seed in PINS:
        site = site_input(seed, build)
        sites.append(dict(site=site, cases=compare(site, build)))
    return dict(turn_cost=2000, days=DAYS, shift_s=SHIFT_S, handling_s=HANDLING_S,
                clearance_s=CLEAR_S, starts=STARTS, extra_daily=EXTRA, duration=DURATION,
                queries=QUERIES, sites=sites)


def table(data):
    lines = ['Labor in seconds. Both gains are yard time vs never clearing.',
             'Forced clears on notice (day 1 without an order). A dash means staging remains.',
             'seed order  base extra   walk handle clear   yard    gain  forced  open day  final out + back']
    for item in data['sites']:
        for name in STARTS:
            case = item['cases'][name]
            total = case['totals']
            gain = total['yard_s'] - case['never']['yard_s']
            forced = case['immediate']['yard_s'] - case['never']['yard_s']
            day = str(case['cleared_day'] or '-')
            out, back = case['final_route']['trips']
            lines.append(f"{item['site']['seed']:4} {name:5} {total['standing']:5} "
                         f"{total['order']:5} {total['walk_s']:6} {total['handling_s']:6} "
                         f"{total['clearance_s']:5} {total['yard_s']:6} {gain:+7} {forced:+7} {day:>9}  "
                         f"{out['seconds']} + {back['seconds']}")
    return '\n'.join(lines)


if __name__ == '__main__':
    build = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    data = experiment(build)
    folder = build / 'env2'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print(table(data))
