"""ENV4. Follow the open ENV3 passages through eight wet intervals after work ends."""
from fractions import Fraction
from hashlib import sha256
import json
from math import ceil
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env3'))
from survey import inputs, kiln

ENV3 = 'a30126d00441dc513f119bab7fe41e2aed35720e5b0f1546f628a8c1c826947b'
INTERVALS, INFLOW_L, BATCH_L, PUMP_LPS = 8, 15000, 15000, 10
LIMITS_CM = (30, 20, 40)
TRIPS = 3


def volume_l(edges, level):
    """Integrate rectangular sections over linear floors. Round up once per gallery."""
    total = Fraction(0)
    for edge in edges:
        for a, b in zip(edge['path'], edge['path'][1:]):
            area = edge['width_cm'] * 100 * (abs(b[0] - a[0]) + abs(b[1] - a[1]))
            low, high = sorted((a[2], b[2]))
            if level >= high:
                total += Fraction(area * (2 * level - low - high), 2)
            elif level > low:
                # Only the low end is submerged. The wet length scales with depth.
                total += Fraction(area * (level - low)**2, 2 * (high - low))
    return ceil(total / 1000)  # cubic centimetres to litres


def basin(part, limit_cm):
    """Require one communicating low point, including any connected blind tails."""
    edges = part['edges']
    segments = [(tuple(a), tuple(b)) for e in edges for a, b in zip(e['path'], e['path'][1:])]
    points = {p for segment in segments for p in segment}
    bottom = min(points, key=lambda p: p[2])
    lip = min(part['nodes'][side][2] for side in ('west', 'east'))
    # Every station must drain downhill or level to the same bottom.
    reached = {bottom}
    while len(reached) < len(points):
        uphill = {b for pair in segments for a, b in (pair, pair[::-1])
                  if a in reached and b[2] >= a[2]}
        if uphill <= reached:
            raise ValueError('multiple basins outside ENV4')
        reached.update(uphill)
    closures = {}
    for edge in edges:
        level = min(p[2] for p in edge['path']) + limit_cm
        if level <= lip:
            closures[edge['id']] = volume_l(edges, level)
    return dict(depth_cm=lip - bottom[2], capacity_l=volume_l(edges, lip),
                closes_at_l=closures)


def wet_step(bowl, held, inflow, maintain):
    available = min(bowl['capacity_l'], held + inflow)
    spill = held + inflow - available
    limits = bowl['closes_at_l']
    due = any(available >= limit for limit in limits.values())
    pumped = min(available, BATCH_L) if due and maintain else 0
    left = available - pumped
    closed = sorted(key for key, limit in limits.items() if left >= limit)
    return dict(inflow_l=inflow, spill_l=spill, pumped_l=pumped, held_l=left,
                labor_s=(pumped + PUMP_LPS - 1) // PUMP_LPS, closed=closed)


def walk(land, part, closed, build):
    # Each inspection is a new snapshot. ENV1 evidence cannot be revoked in place.
    snapshot = dict(part, edges=[e for e in part['edges'] if e['id'] not in closed])
    return kiln.journey(dict(surface=land, working=snapshot), 'working',
                        [kiln.inspect(snapshot)], build)


def follow(land, part, bowl, policy, build):
    if policy not in ('fixed', 'neglect', 'maintain'):
        raise ValueError('unknown policy')
    held = 0
    log = []
    gallery = {e['id'] for e in part['edges']}
    for step in range(1, INTERVALS + 1):
        inflow = 0 if policy == 'fixed' else INFLOW_L
        water = wet_step(bowl, held, inflow, policy == 'maintain')
        held = water['held_l']
        route = walk(land, part, water['closed'], build)
        uses = any(gallery.intersection(leg['legs']) for leg in route['trips'])
        spare = kiln.SHIFT_S - water['labor_s'] - TRIPS * route['walk_s']
        if spare < 0:
            raise ValueError('maintenance and trips exceed the interval budget')
        log.append(dict(step=step, **water, route=route, spare_s=spare,
                        gallery_trips=TRIPS if uses else 0))
    return dict(log=log, first_loss=next((d['step'] for d in log if not d['gallery_trips']), None),
                gallery_trips=sum(d['gallery_trips'] for d in log),
                pump_s=sum(d['labor_s'] for d in log), spare_s=sum(d['spare_s'] for d in log))


def compare(land, part, fixed, limit, build):
    bowl = basin(part, limit)
    neglected = follow(land, part, bowl, 'neglect', build)
    maintained = follow(land, part, bowl, 'maintain', build)
    # Identical inspection and pumping schedule for either traffic assumption.
    saved = sum(a['route']['walk_s'] - b['route']['walk_s']
                for a, b in zip(neglected['log'], maintained['log'], strict=True))
    cost = maintained['pump_s']
    capacity = min((kiln.SHIFT_S - d['labor_s']) // d['route']['walk_s']
                   for arm in (neglected, maintained) for d in arm['log'])
    return dict(limit_cm=limit, basin=bowl, neglect=neglected, maintain=maintained,
                max_matched_trips=capacity,
                lost_trips=fixed['gallery_trips'] - neglected['gallery_trips'],
                gain_s=maintained['spare_s'] - neglected['spare_s'], single_gain_s=saved - cost,
                min_trips=cost // saved + 1 if saved > 0 else None)


def site(row, build):
    seed = row['seed']
    terrain = inputs.make_site(seed, build)
    land = kiln.surface.generate(terrain, build)
    parts = kiln.workings.generate(terrain, build)
    digest = sha256(inputs.canonical([land, parts]).encode()).hexdigest()
    if digest != row['digest']:
        raise ValueError(f'ENV3 site mismatch at {seed}')
    part = parts['working']
    fixed = follow(land, part, basin(part, LIMITS_CM[0]), 'fixed', build)
    inherited = row['runs']['early']['final_route']
    if fixed['log'][0]['route'] != inherited:
        raise ValueError('day 12 route changed')
    # Isolate the contribution of excavations outside the actual through walk.
    # Keep the journey graph unchanged. Only the storage calculation loses the tail.
    used = {edge for trip in inherited['trips'] for edge in trip['legs']}
    through = [e for e in part['edges'] if e['id'] in used]
    diagnostic = None
    if len(through) < len(part['edges']):
        reduced = basin(dict(part, edges=through), LIMITS_CM[0])
        run = follow(land, part, reduced, 'neglect', build)
        diagnostic = dict(basin=reduced, first_loss=run['first_loss'])
    return dict(seed=seed, site=row['site'], origin=row['outcome'], fixed=fixed,
                without_tail_storage=diagnostic,
                trials=[compare(land, part, fixed, limit, build) for limit in LIMITS_CM])


def rate_check(sites, rate):
    """Reprice the same batches and journeys, checking the shift at each rate."""
    net = 0
    for entry in sites:
        trial = entry['trials'][0]
        net -= trial['neglect']['spare_s']
        for step in trial['maintain']['log']:
            spare = step['spare_s'] + step['labor_s'] - (step['pumped_l'] + rate - 1) // rate
            if spare < 0:
                raise ValueError('pump rate makes the schedule infeasible')
            net += spare
    return dict(lps=rate, net_s=net)


def experiment(build):
    raw = (build / 'env3' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV3:
        raise ValueError('expected the frozen ENV3 comparison')
    rows = json.loads(raw)['rows']
    active = [r for r in rows if 'runs' in r and not r['runs']['early']['staging_left']]
    sites = [site(row, build) for row in active]
    return dict(source=ENV3, intervals=INTERVALS, inflow_l=INFLOW_L, batch_l=BATCH_L,
                pump_lps=PUMP_LPS, trips=TRIPS, budget_s=kiln.SHIFT_S,
                limits_cm=list(LIMITS_CM), sites=sites,
                rates=[rate_check(sites, rate) for rate in (9, 10, 11)])


def table(data):
    lines = ['First loss is the first interval taking the road without pumping.',
             'Gain is spare labor vs neglect. Minimum trips per interval for a strict gain.',
             'seed  origin      basin cm  first loss  pump s  gain (1)  gain (3)  min trips']
    for entry in data['sites']:
        trial = entry['trials'][0]
        lines.append(f"{entry['seed']:4}  {entry['origin']:<10} {trial['basin']['depth_cm']:9}"
                     f" {trial['neglect']['first_loss'] or '-':>11} {trial['maintain']['pump_s']:7}"
                     f" {trial['single_gain_s']:9} {trial['gain_s']:9} {trial['min_trips'] or '-':>10}")
    for i, limit in enumerate(data['limits_cm']):
        trials = [s['trials'][i] for s in data['sites']]
        kept = [sum(bool(t[p]['log'][-1]['gallery_trips']) for t in trials)
                for p in ('neglect', 'maintain')]
        lines.append(f"{limit} cm | final gallery use out of {len(trials)} sites"
                     f" | neglected {kept[0]} | maintained {kept[1]}"
                     f" | maintenance saves labor at {sum(t['gain_s'] > 0 for t in trials)}")
    lines.append('Total gain at 30 cm and three trips | ' + ' | '.join(
        f"{r['lps']} L/s {r['net_s']:+} s" for r in data['rates']))
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    report = experiment(root)
    folder = root / 'env4'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(report) + '\n')
    print(table(report))
