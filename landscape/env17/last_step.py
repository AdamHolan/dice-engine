"""ENV17. Allow one final five-metre side advance on an unfilled clay order."""
from collections import Counter
from fractions import Fraction
from math import ceil, hypot
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env16'))
import branches as b
from branches import e, inputs, workings

ENV16 = '259d97d8d5b0ba72025463d48751788963c5396c24cc59edb8e60ae5a608c95d'
TURNS = (b.TURN, b.TURN//2)


def sample(grid, field, x2, y2):
    """Bilinear value at integer half-metres. Keep fractions until the final charge."""
    pitch = 2*grid['step_m']
    i = min(x2//pitch, grid['cols']-2)
    j = min(y2//pitch, grid['rows']-2)
    dx, dy = x2-i*pitch, y2-j*pitch
    if min(x2, y2) < 0 or max(dx, dy) > pitch:
        raise ValueError('sample outside grid')
    total = sum(wx*wy*grid[field][(j+y)*grid['cols']+i+x]
                for x, wx in enumerate((pitch-dx, dx))
                for y, wy in enumerate((pitch-dy, dy)))
    return Fraction(total, pitch*pitch)


def offer(site, p, incoming, direction, turn):
    terrain, seam, limits = site['terrain'], site['clay'], site['limits']
    x, y, z = p
    u, v = x+5*direction[0], y+5*direction[1]
    if not (0 <= u <= (terrain['cols']-1)*10 and 0 <= v <= (terrain['rows']-1)*10):
        return None
    height = limits['gallery_height_cm']
    target = seam['bottom_cm'] + (seam['top_cm']-seam['bottom_cm']-height)//2
    rise = limits['max_grade_per_mille']//2
    dz = max(-rise, min(rise, target-z))
    roof = sample(terrain, 'bed_cm', 2*u, 2*v) - z-dz-height
    if roof < workings.MIN_COVER_CM:
        return None
    floor = z + Fraction(dz, 2)
    thickness = min(seam['top_cm'], floor+height) - max(seam['bottom_cm'], floor)
    quality = sample(seam, 'richness', x+u, y+v)
    clay = (quality*thickness)//2
    score = clay - (turn if incoming != direction else 0)
    if score <= 0:
        return None
    return dict(start=p, end=(u, v, z+dz), cm=ceil(hypot(500, dz)),
                clay=clay, score=score, roof_half_cm=int(2*roof))


def prior(working, log, limit):
    """Reconstruct live tips, spent lengths and all occupied ten-metre steps."""
    left, paths, tips = {}, {}, {}
    occupied, blocked = set(), set()

    def reserve(a, z):
        if abs(a[0]-z[0])+abs(a[1]-z[1]) != 10:
            raise ValueError('unexpected old grid')
        blocked.add(((a[0]+z[0])//2, (a[1]+z[1])//2))

    for side, crew in working['crews'].items():
        left[side] = limit - crew['length_cm']
        path = paths[side] = list(map(tuple, crew['path']))
        occupied.update(path)
        for a, z in zip(path, path[1:]):
            reserve(a, z)
    for work in log:
        arrivals = Counter(tuple(m['end']) for m in work['moves'].values())
        for side, move in work['moves'].items():
            a, z = tuple(move['start']), tuple(move['end'])
            reserve(a, z)
            left[side] -= move['cm']
            tips[side] = None if z in occupied or arrivals[z] > 1 else (a, z)
        occupied.update(arrivals)
    if min(left.values()) < 0:
        raise ValueError('old allowance exceeded')
    return left, paths, tips, blocked


def choose(site, crew, path, tip, left, blocked, policy, turn):
    """A new launch starts perpendicular to the old drive. A live tip may continue."""
    choices = []
    for i in ([1] if tip else range(1, len(path)-1)):
        if not tip and crew['roof_cm'][i] < workings.MIN_COVER_CM:
            continue
        a, p = tip if tip else (path[i-1], path[i])
        incoming = b.heading(a, p)
        for rank, direction in enumerate(b.DIRECTIONS):
            if not tip and sum(x*y for x, y in zip(incoming, direction)):
                continue
            move = offer(site, p, incoming, direction, turn)
            if not move or move['cm'] > left or move['end'][:2] in blocked:
                continue
            score = move['score'], move['roof_half_cm']
            key = (i, *score, -rank) if policy == 'nearest' else (*score, i, -rank)
            choices.append((key, dict(move, launch=tip is None)))
    return max(choices, key=lambda c: c[0])[1] if choices else None


def finish(site, working, log, policy, turn):
    """Both crews decide against the same previous geometry, with no retargeting."""
    left, paths, tips, blocked = prior(working, log, site['limits']['max_dig_m_per_crew']*100)
    moves, stops = {}, {}
    for side in workings.CREWS:
        if side in tips and tips[side] is None:
            stops[side] = 'breakthrough'
        elif not 500 <= left[side] < 1000:
            stops[side] = 'outside allowance band'
        else:
            move = choose(site, working['crews'][side], paths[side], tips.get(side),
                          left[side], blocked, policy, turn)
            if move:
                moves[side] = move
            else:
                stops[side] = 'no eligible face'
    if len(moves) == 2:
        a, z = moves.values()
        if a['end'][:2] == z['end'][:2]:
            if a['start'] == z['start']:
                raise ValueError('overlapping side attempts')
            if a['end'] != z['end']:
                stops = {side: 'floor mismatch' for side in moves}
                moves = {}
    return dict(moves=moves, stops=stops, remaining_cm=left,
                clay=sum(m['clay'] for m in moves.values()))


def compare(site, control, mine, unit, policy, turn, build):
    trial = mine['outcomes'][str(unit)]
    ref = trial['policies'][policy]
    work, after = None, None
    balances = []
    for order, old in zip(trial['stop'], ref['balances'], strict=True):
        demand = order['requested']
        if work is None and old['filled'] < demand:
            if old['rounds'] != len(ref['log']):
                raise ValueError('earlier request has not exhausted the full steps')
            work = finish(site, control['histories']['working'], ref['log'], policy, turn)
            work['request'] = demand
            if work['moves']:
                after = b.survey(site, control, ref['log'] + [work], build)
        total = unit*old['filled'] + old['stock'] + (work['clay'] if work else 0)
        filled = min(demand, total//unit)
        balances.append(dict(filled=filled, stock=total-filled*unit))
    return dict(work=work, after=after, balances=balances)


def tally(counts, run, mine, unit, policy):
    trial = mine['outcomes'][str(unit)]
    ref = trial['policies'][policy]
    work, after = run['work'], run['after']
    counts['layouts'] += 1
    if not work:
        return
    counts['short'] += 1
    counts['mismatches'] += 'floor mismatch' in work['stops'].values()
    if not after:
        return
    moves = work['moves']
    prior_shape = ref['expanded'] or mine['ceiling']
    extra = run['balances'][-1]['filled'] - ref['balances'][-1]['filled']
    counts['dug'] += 1
    counts['steps'] += len(moves)
    counts['launches'] += sum(m['launch'] for m in moves.values())
    counts['first_branch'] += not ref['log']
    counts['more'] += extra > 0
    counts['loads'] += extra
    counts['completed'] += run['balances'][-1]['filled'] == trial['stop'][-1]['requested']
    for key in ('junctions', 'tips', 'cycles'):
        counts[key] += after[key]-prior_shape[key]
    counts['contacts'] += len(moves) == 2 and moves['west']['end'] == moves['east']['end']
    counts['joins'] += after['through'] and not prior_shape['through']
    counts['walk_changes'] += after['walk'] != prior_shape['walk']


def experiment(build):
    previous = b.load(build, 'env16', ENV16)
    controls = b.load(build, 'env1a', e.ENV1A)['evidence']
    mines = {r['seed']: r for r in previous['cases']}
    totals = {}
    cases = []
    for pair in e.iter_pairs(build):
        seed = pair['seed']
        if seed not in mines:
            continue
        case = dict(seed=seed)
        for arm in e.ARMS:
            site, mine, control = pair[arm], mines[seed][arm], controls[seed][arm]
            if not site['id'] == mine['site'] == control['site'] or site['terrain']['step_m'] != 10:
                raise ValueError('unexpected placement')
            results = case[arm] = {}
            for unit in e.LOADS:
                for turn in TURNS:
                    for policy in b.POLICIES:
                        key = f'{unit}/{turn}/{policy}'
                        run = compare(site, control, mine, unit, policy, turn, build)
                        results[key] = run
                        counts = totals.setdefault(key, {}).setdefault(arm, Counter())
                        tally(counts, run, mine, unit, policy)
        cases.append(case)
    return dict(source=ENV16, excluded=previous['excluded'], cases=cases, totals=totals)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env17'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data)+'\n')
    print('units/turn/rule       mouths   short dug steps starts loads filled joins cycles')
    for key, layouts in data['totals'].items():
        for arm, t in layouts.items():
            print(f"{key:22} {arm:8} {t['short']:5} {t['dug']:3} {t['steps']:5} {t['launches']:6}"
                  f" {t['loads']:5} {t['completed']:6} {t['joins']:5} {t['cycles']:6}")
