"""ENV16. Restart one exposed face per crew within the original excavation allowance."""
from collections import Counter, defaultdict
from hashlib import sha256
import json
from math import ceil, hypot
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env15'))
import expansion as e
from expansion import baseline, inputs, workings

ENV15 = '5278eb08ea201b3d01211418062004a5dc2c76216d91a60136e281dddf1ee736'
POLICIES = ('richest', 'nearest')
DIRECTIONS = ((1, 0), (0, 1), (-1, 0), (0, -1))
TURN = 2000


def heading(a, b):
    return ((b[0]-a[0])//10, (b[1]-a[1])//10)


def offer(site, start, incoming, direction):
    """ENV1 midpoint yield on a covered 10 m advance, with no entrance exception."""
    grid, seam, limits = site['terrain'], site['clay'], site['limits']
    x, y, z = start
    u, v = x + 10*direction[0], y + 10*direction[1]
    if not (0 <= u < 10*grid['cols'] and 0 <= v < 10*grid['rows']):
        return None
    height = limits['gallery_height_cm']
    target = seam['bottom_cm'] + (seam['top_cm']-seam['bottom_cm']-height)//2
    rise = limits['max_grade_per_mille']
    dz = max(-rise, min(rise, target-z))
    roof = grid['bed_cm'][v//10*grid['cols'] + u//10] - z-dz-height
    if roof < workings.MIN_COVER_CM:
        return None

    # Both endpoints are covered. Compute the bilinear index at the midpoint
    # in integer units and round down only after multiplying by clay thickness.
    step = seam['step_m']
    col = min((x+u)//2//step, seam['cols']-2)
    row = min((y+v)//2//step, seam['rows']-2)
    dx, dy = (x+u)//2-col*step, (y+v)//2-row*step
    quality = sum(wx*wy*seam['richness'][(row+j)*seam['cols']+col+i]
                  for i, wx in enumerate((step-dx, dx))
                  for j, wy in enumerate((step-dy, dy)))
    floor = 2*z + dz
    thickness = min(2*seam['top_cm'], floor+2*height) - max(2*seam['bottom_cm'], floor)
    clay = quality*thickness//(2*step*step)
    score = clay - (TURN if direction != incoming else 0)
    if score <= 0:
        return None
    return dict(start=start, end=(u, v, z+dz), cm=ceil(hypot(1000, dz)),
                clay=clay, score=score, roof=roof)


def edges(path):
    return [tuple(sorted((a, b))) for a, b in zip(path, path[1:])]


def choose(site, crew, branch, left, dug, occupied, policy):
    """Only examine exposed stations on this crew's own original drive or its new tip."""
    primary = list(map(tuple, crew['path']))
    path = branch or primary
    starts = [len(path)-1] if branch else range(1, len(path)-1)
    visited = {p[:2] for p in primary + branch}
    choices = []
    for i in starts:
        if not branch and crew['roof_cm'][i] < workings.MIN_COVER_CM:
            continue
        p = path[i]
        incoming = heading(path[i-1], p)
        for rank, direction in enumerate(DIRECTIONS):
            if not branch and any(a*b for a, b in zip(direction, incoming)):
                continue
            move = offer(site, p, incoming, direction)
            if not move or move['cm'] > left:
                continue
            q = move['end']
            if (q[:2] in visited or occupied.get(q[:2], q) != q or
                    tuple(sorted((p, q))) in dug):
                continue
            local = (move['score'], move['roof'])
            key = (i, *local, -rank) if policy == 'nearest' else (*local, i, -rank)
            choices.append((key, move))
    return max(choices, default=(None, None), key=lambda item: item[0])[1]


def extend(site, working, policy):
    """Yield one simultaneous round at a time. Do no work between requests."""
    if policy not in POLICIES or site['terrain']['step_m'] != 10:
        raise ValueError('expected a known policy on the ENV1 grid')
    crews = working['crews']
    cap = 100*site['limits']['max_dig_m_per_crew']
    remaining = {k: cap-c['length_cm'] for k, c in crews.items()}
    branches = {k: [] for k in crews}
    occupied, dug = {}, set()
    for crew in crews.values():
        path = list(map(tuple, crew['path']))
        for p in path:
            if occupied.setdefault(p[:2], p) != p:
                raise ValueError('overlapping floors outside the model')
        dug.update(edges(path))

    active = list(workings.CREWS)
    while active:
        proposals = {}
        for side in active:
            if remaining[side] >= 1000:
                move = choose(site, crews[side], branches[side], remaining[side], dug, occupied, policy)
                if move:
                    proposals[side] = move
        if not proposals:
            return
        arrivals = Counter(m['end'] for m in proposals.values())
        if len({p[:2] for p in arrivals}) != len(arrivals):
            raise ValueError('incompatible simultaneous floor heights')
        active = []
        new = {}
        for side, move in proposals.items():
            p, q = move['start'], move['end']
            remaining[side] -= move['cm']
            if not branches[side]:
                branches[side].append(p)
            branches[side].append(q)
            edge = tuple(sorted((p, q)))
            if new.setdefault(edge, move['clay']) != move['clay']:
                raise ValueError('inconsistent shared clay')
            if q[:2] not in occupied and arrivals[q] == 1:
                active.append(side)
        dug.update(new)
        occupied.update({p[:2]: p for p in arrivals})
        yield dict(moves=proposals, clay=sum(new.values()), steps=len(new))


def orders(mine, unit, rounds):
    """Only an unmet order at the old stopping point can start or resume a branch."""
    old = mine['trials'][str(unit)]
    extra = 0
    log, balances = [], []
    for ref in old:
        total = ref['filled']*unit + ref['stock'] + extra
        while total < ref['requested']*unit:
            if ref['round'] != len(mine['history'])-1:
                raise ValueError('old faces still active')
            work = next(rounds, None)
            if work is None:
                break
            log.append(work)
            total += work['clay']
            extra += work['clay']
        filled = min(ref['requested'], total//unit)
        balances.append(dict(filled=filled, stock=total-unit*filled, rounds=len(log)))
    return log, balances


def station_edges(working):
    """Split existing walks at stations without adding another rounding charge."""
    result = {}
    for edge in working['edges']:
        path = list(map(tuple, edge['path']))
        foot = edge['seconds']['foot']
        # Allocate rounded cumulative times along each directed traversal.
        forward = [workings._cost(path[:i+1], edge['width_cm'])['foot'][0]
                   for i in range(len(path))]
        back = [workings._cost(path[i:], edge['width_cm'])['foot'][1]
                for i in range(len(path))]
        if [forward[-1], back[0]] != foot:
            raise ValueError('changed original walk')
        for i, (a, b) in enumerate(zip(path, path[1:])):
            costs = [forward[i+1]-forward[i], back[i]-back[i+1]]
            if a > b:
                a, b, costs = b, a, costs[::-1]
            if result.setdefault((a, b), costs) != costs:
                raise ValueError('inconsistent shared step')
    return result


def graph(site, working, log):
    """Represent physical segments once and expose every exact junction to ENV1."""
    steps = station_edges(working)
    width = site['limits']['gallery_width_cm']
    for work in log:
        for move in work['moves'].values():
            a, b = sorted((tuple(move['start']), tuple(move['end'])))
            steps[a, b] = workings._cost([a, b], width)['foot']
    names = {tuple(site['nodes'][k]): k for k in workings.CREWS}
    neighbors = defaultdict(set)
    links = []
    for i, ((a, b), costs) in enumerate(sorted(steps.items())):
        neighbors[a].add(b)
        neighbors[b].add(a)
        for p in (a, b):
            names.setdefault(p, f'b_station_{len(names)}')
        links.append(dict(id=f'b_step_{i}', a=names[a], b=names[b], path=[list(a), list(b)],
                          width_cm=width, height_cm=site['limits']['gallery_height_cm'],
                          seconds=dict(foot=costs, cart=[None, None])))
    nodes = {k: list(p) for p, k in names.items()}
    part = dict(site=site['id'], kind='working', nodes=nodes, edges=links, block=None,
                stops=working['stops'], reasons=['Active foot galleries'])
    inputs.validate_part(site, part, 'working')
    seen, pending = set(), [tuple(nodes['west'])]
    while pending:
        p = pending.pop()
        if p not in seen:
            seen.add(p)
            pending.extend(neighbors[p])
    through = tuple(nodes['east']) in seen
    shape = dict(through=through, junctions=sum(len(n) >= 3 for n in neighbors.values()),
                 tips=sum(len(n) == 1 and names[p] not in workings.CREWS for p, n in neighbors.items()),
                 cycles=len(links)-len(names)+(1 if through else 2))
    return part, shape


def survey(site, control, log, build):
    part, shape = graph(site, control['histories']['working'], log)
    inspect = dict(id='visit', at_s=0, kind='inspect', actor='walker',
                   edges=[edge['id'] for edge in part['edges']])
    trips = baseline.travel.compare(control['surface'], part, [inspect], baseline.QUERIES[::3], build)
    return dict(shape, walk=[t['chosen']['seconds'] for t in trips])


def compare(site, control, mine, build):
    if not site['id'] == control['site'] == mine['site']:
        raise ValueError('different placements')
    working = control['histories']['working']
    base = survey(site, control, [], build)
    last = mine['history'][-1]
    if base['walk'] != last['walk'] or base['through'] != last['through']:
        raise ValueError('splitting the old graph changed a route')
    cap = 100*site['limits']['max_dig_m_per_crew']
    left = {side: cap-crew['length_cm'] for side, crew in working['crews'].items()}
    if min(left.values()) < 0:
        raise ValueError('original crew over budget')
    exposed = [side for side, crew in working['crews'].items() if left[side] >= 1000
               and any(roof >= workings.MIN_COVER_CM for roof in crew['roof_cm'][1:-1])]
    outcomes = {}
    for unit in e.LOADS:
        ref = mine['trials'][str(unit)]
        policies = {}
        for policy in POLICIES:
            log, balances = orders(mine, unit, extend(site, working, policy))
            change = dict(junctions=0, tips=0, cycles=0, new_crossing=0, faster_walk=0)
            after = None
            if log:
                after = survey(site, control, log, build)
                for key in ('junctions', 'tips', 'cycles'):
                    change[key] = after[key]-base[key]
                change['new_crossing'] = int(after['through'] and not base['through'])
                effects = [baseline.outcome(a, b) for a, b in zip(base['walk'], after['walk'])]
                change['faster_walk'] = int(any(v in ('faster', 'opened') for v in effects))
            policies[policy] = dict(log=log, balances=balances, expanded=after, **change)
        outcomes[str(unit)] = dict(stop=ref, policies=policies)
    return dict(site=mine['site'], ceiling=base, remaining_cm=left, exposed=exposed,
                outcomes=outcomes)


def summarize(cases, arm, unit, policy):
    totals = Counter()
    for case in cases:
        mine = case[arm]
        trial = mine['outcomes'][str(unit)]
        old = trial['stop'][-1]
        run = trial['policies'][policy]
        log = run['log']
        new = run['balances'][-1]
        totals['short'] += old['unfilled'] > 0
        if old['unfilled'] and not log:
            if max(mine['remaining_cm'].values()) < 1000:
                totals['no_budget'] += 1
            elif not mine['exposed']:
                totals['no_cover'] += 1
            else:
                totals['no_face'] += 1
        totals['started'] += bool(log)
        totals['drives'] += len(log[0]['moves']) if log else 0
        totals['steps'] += sum(day['steps'] for day in log)
        totals['clay'] += sum(day['clay'] for day in log)
        totals['more'] += new['filled'] > old['filled']
        totals['loads'] += new['filled'] - old['filled']
        totals['completed'] += old['unfilled'] > 0 and new['filled'] == old['requested']
        for key in ('junctions', 'tips', 'cycles', 'new_crossing', 'faster_walk'):
            totals[key] += run[key]
    return totals


def load(build, name, expected):
    raw = (build / name / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != expected:
        raise ValueError(f'expected frozen {name} ledger')
    return json.loads(raw)


def experiment(build):
    old = load(build, 'env15', ENV15)
    controls = load(build, 'env1a', e.ENV1A)['evidence']
    mines = {c['seed']: c for c in old['cases']}
    cases = []
    for pair in e.iter_pairs(build):
        seed = pair['seed']
        if seed in mines:
            cases.append(dict(seed=seed, **{
                a: compare(pair[a], controls[seed][a], mines[seed][a], build) for a in e.ARMS}))
    totals = {str(u): {a: {p: summarize(cases, a, u, p) for p in POLICIES}
                       for a in e.ARMS} for u in e.LOADS}
    return dict(source=ENV15, excluded=old['excluded'], cases=cases, totals=totals)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env16'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data)+'\n')
    print('index  layout   rule      short started drives steps loads filled junctions tips cycles joins')
    for unit, layouts in data['totals'].items():
        for arm, policies in layouts.items():
            for policy, v in policies.items():
                print(f"{unit:5}  {arm:8} {policy:9} {v['short']:5} {v['started']:7} {v['drives']:6}"
                      f" {v['steps']:5} {v['loads']:5} {v['completed']:6} {v['junctions']:9}"
                      f" {v['tips']:4} {v['cycles']:6} {v['new_crossing']:5}")
