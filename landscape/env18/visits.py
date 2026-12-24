"""ENV18. Two return visits from one mouth, with or without a pre-branch survey."""
from collections import Counter, defaultdict
from heapq import heappop, heappush
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env17'))
from last_step import ENV16, b, e, inputs

ENV17 = 'f339627ee1e1810a60612e6b0d8c67904ea6be24e3a580bda80eb58de3c7a89a'
RULE = '10000/2000/richest'
TRIALS = {'360': (360, 0), '240': (240, 0), '480': (480, 0), '360-south': (360, 1)}


def layouts(build):
    """Recreate the final fixed mine. Old edge numbers do not survive a resurvey."""
    controls = b.load(build, 'env1a', e.ENV1A)['evidence']
    branches = b.load(build, 'env16', ENV16)
    finished = b.load(build, 'env17', ENV17)
    old = {c['seed']: c for c in branches['cases']}
    new = {c['seed']: c for c in finished['cases']}
    if branches['source'] != b.ENV15 or finished['source'] != ENV16 or old.keys() != new.keys():
        raise ValueError('different site histories')
    for pair in e.iter_pairs(build):
        seed = pair['seed']
        if seed not in new:
            continue
        for arm in e.ARMS:
            site, control, mine = pair[arm], controls[seed][arm], old[seed][arm]
            if not site['id'] == control['site'] == mine['site']:
                raise ValueError('different placements')
            working = control['histories']['working']
            ref = mine['outcomes']['10000']['policies']['richest']
            last = new[seed][arm][RULE]
            log = ref['log'] + ([last['work']] if last['after'] else [])
            shape = last['after'] or ref['expanded'] or mine['ceiling']
            part, measured = b.graph(site, working, log)
            if any(shape[k] != v for k, v in measured.items()):
                raise ValueError('unexpected final shape')
            original = b.station_edges(working)
            chart = set()
            for edge in part['edges']:
                key = tuple(sorted(map(tuple, edge['path'])))
                if key in original:
                    if original[key] != edge['seconds']['foot']:
                        raise ValueError('old walk changed')
                    chart.add(edge['id'])
            if len(chart) != len(original):
                raise ValueError('missing old leg')
            yield seed, arm, control['surface'], part, chart, shape


def passages(part):
    """Use physical stations for all choices. IDs are opaque receipts for replay."""
    exits = defaultdict(dict)
    for edge in part['edges']:
        a, z = map(tuple, edge['path'])
        out, back = edge['seconds']['foot']
        if not out or not back or z in exits[a]:
            raise ValueError('expected distinct two-way foot steps')
        exits[a][z] = edge['id'], out, back
        exits[z][a] = edge['id'], back, out
    return exits


def paths(exits, origin, allowed=None, reverse=False):
    """Shortest paths on walked legs. Break equal times by station sequence."""
    queue = [(0, (origin,))]
    found = {}
    while queue:
        cost, route = heappop(queue)
        p = route[-1]
        if p in found:
            continue
        found[p] = cost, route
        for q, (key, out, back) in exits[p].items():
            if q not in found and (allowed is None or key in allowed):
                heappush(queue, (cost + (back if reverse else out), route + (q,)))
    return found


def visit(exits, west, chart, remembered, budget, rotation):
    """Only a completed first traversal adds a usable leg. Always reserve a retreat."""
    walked = set(remembered)
    elapsed, here, steps = 0, west, []
    while True:
        home = paths(exits, west, walked, reverse=True)
        choices = []
        for p, (approach, route) in paths(exits, here, walked).items():
            # At a visited station the visitor can gauge one step in each direction.
            for q, (key, out, back) in exits[p].items():
                if key in walked or elapsed + approach + out + back + home[p][0] > budget:
                    continue
                dx, dy = q[0]-p[0], q[1]-p[1]
                span = abs(dx)+abs(dy)
                direction = b.DIRECTIONS.index((dx//span, dy//span))
                rank = (approach, key in chart, (direction-rotation) % 4, p)
                choices.append((rank, route + (q,)))
        route = min(choices)[1] if choices else home[here][1][::-1]
        for q in route[1:]:
            key, out, _ = exits[here][q]
            elapsed += out
            steps.append(key)
            walked.add(key)
            here = q
        if not choices:
            break
    if here != west or elapsed > budget:
        raise ValueError('failed to return')
    # Openings seen along the route do not establish where unwalked exits lead.
    noticed = {edge for p in home for edge, _, _ in exits[p].values()} - walked
    return dict(steps=steps, seconds=elapsed, walked=sorted(walked), openings=sorted(noticed))


def bounds(exits, west, east):
    """Evaluation only. Cheapest individual return trips with complete information."""
    outward = paths(exits, west)
    home = paths(exits, west, reverse=True)
    crossing = outward[east][0] + home[east][0] if east in outward else None
    steps = {}
    for p in outward:
        for q, (key, out, back) in exits[p].items():
            if p < q:
                steps[key] = min(outward[p][0] + out + home[q][0],
                                 outward[q][0] + back + home[p][0])
    return dict(east=crossing, steps=steps)


def survey_routes(surface, part, records, build):
    """One hypothetical ENV1 inspection per distinct evidence set, never a movement."""
    events, queries = [], []
    for i, keys in enumerate(records):
        actor = f'record-{i}'
        events.append(dict(kind='inspect', id=actor, actor=actor, at_s=0, edges=sorted(keys)))
        queries.extend(dict(q, actor=actor) for q in b.baseline.QUERIES[::3])
    answers = b.baseline.travel.compare(surface, part, events, queries, build)
    return {keys: [a['chosen']['seconds'] for a in answers[2*i:2*i+2]]
            for i, keys in enumerate(records)}


def compare(surface, part, chart, shape, build):
    exits = passages(part)
    west, east = (tuple(part['nodes'][side]) for side in ('west', 'east'))
    all_keys = {edge['id'] for edge in part['edges']}
    records = dict.fromkeys([frozenset(), frozenset(chart), frozenset(all_keys)])
    runs = {}
    for label, (budget, rotation) in TRIALS.items():
        modes = runs[label] = {}
        for mode, prior in [('blank', set()), ('survey', chart)]:
            visits = modes[mode] = []
            remembered = set()
            for _ in range(2):
                day = visit(exits, west, prior, remembered, budget, rotation)
                day['new_side_steps'] = len(set(day['walked']) - remembered - chart)
                remembered = set(day['walked'])
                known = remembered | prior
                day['reached_east'] = east in paths(exits, west, remembered)
                day['known_through'] = east in paths(exits, west, known)
                records[frozenset(known)] = None
                visits.append(day)
    routes = survey_routes(surface, part, records, build)
    minimum = bounds(exits, west, east)
    if routes[frozenset(all_keys)] != shape['walk'] or (minimum['east'] is not None) != shape['through']:
        raise ValueError('finished routes changed')
    for modes in runs.values():
        for mode, visits in modes.items():
            for day in visits:
                evidence = set(day['walked']) | (chart if mode == 'survey' else set())
                day['walk'] = routes[frozenset(evidence)]
    return dict(site=part['site'], mine=part, chart=sorted(chart), minimum_s=minimum,
                through=shape['through'], prior_through=east in paths(exits, west, chart),
                street=routes[frozenset()],
                surveyed=routes[frozenset(chart)], possible=shape['walk'], runs=runs)


def summarize(cases, label, mode, index):
    counts = Counter()
    for case in cases:
        day = case['runs'][label][mode][index]
        costs = case['minimum_s']['steps']
        reached, chart = set(costs), set(case['chart'])
        budget = TRIALS[label][0]
        walked = set(day['walked'])
        counts['layouts'] += 1
        counts['reachable'] += len(reached)
        counts['side'] += len(reached - chart)
        counts['walked'] += len(walked)
        counts['walked_side'] += len(walked - chart)
        counts['new_side'] += day['new_side_steps']
        counts['complete'] += reached == walked
        counts['unseen_side'] += len(reached - chart - walked - set(day['openings']))
        counts['over_budget'] += sum(cost > budget for cost in costs.values())
        counts['missed_possible_side'] += sum(costs[k] <= budget for k in reached - chart - walked)
        counts['east_in_budget'] += case['through'] and case['minimum_s']['east'] <= budget
        counts['reached_east'] += day['reached_east']
        counts['known_through'] += day['known_through']
        counts['useful'] += day['walk'] != case['street']
        counts['through'] += case['through']
        counts['potential'] += case['possible'] != case['street']
    return counts


def experiment(build):
    cases = [dict(seed=seed, arm=arm, **compare(surface, part, chart, shape, build))
             for seed, arm, surface, part, chart, shape in layouts(build)]
    totals = {label: {mode: [summarize(cases, label, mode, i) for i in range(2)]
                      for mode in ('blank', 'survey')} for label in TRIALS}
    return dict(source=ENV17, rule=RULE, cases=cases, totals=totals)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env18'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data)+'\n')
    print('seconds    prior day  walked  side unseen complete east known useful')
    for label, modes in data['totals'].items():
        for mode, days in modes.items():
            for i, t in enumerate(days, 1):
                print(f"{label:10} {mode:6} {i:2} {t['walked']:7} {t['walked_side']:5}"
                      f" {t['unseen_side']:6} {t['complete']:8} {t['reached_east']:4}"
                      f" {t['known_through']:5} {t['useful']:6}")
