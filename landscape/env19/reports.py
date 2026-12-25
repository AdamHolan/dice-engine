"""ENV19. Travel on a dated account after a single unannounced obstruction."""
from collections import Counter
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env18'))
import visits as v
from visits import inputs

ENV18 = '7788fab7135b8d12f24d9c83c64b750e6f74951adaeabf49a6eda1da2ebc0c9b'
TRIPS = {'out': ('yard', 'pit'), 'back': ('pit', 'yard')}
MODES = ('blank', 'survey')
DAY = 86400
travel = v.b.baseline.travel


def receive(held, claims, day):
    """Keep observation dates on delivery. Reject a contradictory batch atomically."""
    if type(day) is not int or day < 0:
        raise ValueError('invalid delivery day')
    result = held.copy()
    for key, (seen, opened) in claims.items():
        if type(seen) is not int or not 0 <= seen <= day or type(opened) is not bool:
            raise ValueError('invalid dated observation')
        old = held.get(key)
        if old is None or old[0] < seen:
            result[key] = (seen, opened)
        elif old[0] == seen and old[1] != opened:
            raise ValueError('conflicting observations on the same day')
    return result


def query(actor, start, end):
    return dict(actor=actor, mode='foot', start=start, end=end)


def account(case, mode, surface, build):
    """Replay the source evidence and the recipient's plan on the unchanged history."""
    visit = case['runs']['360'][mode][0]
    chart = case['chart'] if mode == 'survey' else []
    claims = {key: (0, True) for key in chart}
    claims.update({key: (1, True) for key in visit['walked']})
    held = receive({}, claims, 3)
    events = [
        dict(id='chart', at_s=0, actor='surveyor', kind='inspect', edges=chart),
        dict(id='copy', at_s=0, actor='visitor', kind='report', edges=chart,
             **{'from': 'surveyor'}),
        dict(id='visit', at_s=DAY, actor='visitor', kind='inspect', edges=visit['walked']),
        dict(id='tell', at_s=3*DAY, actor='traveler', kind='report', edges=sorted(held),
             **{'from': 'visitor'}),
    ]
    queries = [query('traveler', *ends) for ends in TRIPS.values()]
    answers = travel.compare(surface, case['mine'], events, queries, build)
    if (answers[0]['known_open'] != sorted(held) or
            [a['chosen']['seconds'] for a in answers] != visit['walk'] or
            [a['possible']['seconds'] for a in answers] != case['possible']):
        raise ValueError('unexpected change from the first visit')
    plans = {k: a['chosen'] for k, a in zip(TRIPS, answers, strict=True)}
    # Successful walks are shared by the control and every off-route obstruction.
    seen = {k: observations(p['legs'], held) for k, p in plans.items()}
    for receipt in seen.values():
        check_copy(held, receipt)
    return dict(observed=held, plans=plans, seen=seen)


def observations(legs, old):
    return {key: (3, True) for key in legs if key in old}


def check_copy(old, seen):
    fresh = receive(old, seen, 3)
    if receive(fresh, old, 4) != fresh:
        raise ValueError('stale delivery changed newer evidence')


def follow(edges, start, legs):
    """Walk an ordered prefix, charging each actual direction once."""
    here, elapsed = start, 0
    for key in legs:
        edge = edges[key]
        if here not in (edge['a'], edge['b']):
            raise ValueError('noncontiguous plan')
        back = here == edge['b']
        elapsed += edge['seconds']['foot'][int(back)]
        here = edge['a'] if back else edge['b']
    return here, elapsed


def encounter(edges, start, legs, blocked, old):
    """Only an attempted leg reveals its closure."""
    prefix = legs[:legs.index(blocked)]
    here, elapsed = follow(edges, start, prefix)
    if here not in (edges[blocked]['a'], edges[blocked]['b']):
        raise ValueError('obstruction beyond sight')
    seen = observations(prefix, old)
    seen[blocked] = (3, False)
    return dict(at=here, elapsed=elapsed, prefix=prefix, seen=seen), receive(old, seen, 3)


def closure(surface, part, edges, reports, blocked, build):
    """One physical alternative. Each actor starts with the unchanged plan."""
    shut = dict(part, kind='abandoned', block=dict(id='staging', edge=blocked, index=0))
    # The evaluator asks what is physically possible in both directions.
    queries = [query('evaluator', *ends) for ends in TRIPS.values()]
    events, pending = [], []
    for mode, report in reports.items():
        for direction, (start, end) in TRIPS.items():
            legs = report['plans'][direction]['legs']
            if blocked not in legs:
                continue
            actor = mode + '-' + direction
            hit, held = encounter(edges, start, legs, blocked, report['observed'])
            pending.append((actor, hit, report['observed']))
            # Project only the retained open evidence into ENV1's static solver.
            # Its single-clear replay cannot reverse an earlier open inspection.
            known = sorted(key for key, (_, opened) in held.items() if opened)
            if blocked in known:
                raise ValueError('failed to retain the inspection')
            events.append(dict(id=actor, actor=actor, kind='inspect', at_s=0, edges=known))
            queries.extend([query(actor, hit['at'], end), query(actor, hit['at'], start),
                            query(actor, start, end)])
    answers = iter(travel.compare(surface, shut, events, queries, build))
    possible = {k: next(answers)['possible']['seconds'] for k in TRIPS}
    hits = {}
    for actor, hit, old in pending:
        onward, retreat, later = (next(answers)['chosen'] for _ in range(3))
        failed = onward['seconds'] is None
        rest = retreat if failed else onward
        if rest['seconds'] is None:
            raise ValueError('lost the walked way home')
        hit['seen'].update(observations(rest['legs'], old))
        check_copy(old, hit['seen'])
        # Traveling on known legs updates dates without changing the available routes.
        hits[actor] = dict(hit, failed=failed, rest=rest['legs'],
                           total=hit['elapsed']+rest['seconds'], next_plan=later)
    return dict(edge=blocked, possible=possible, hits=hits)


def compare(case, surface, build):
    part = case['mine']
    if not surface['site'] == case['site'] == part['site'] or part['block'] is not None:
        raise ValueError('expected the same open mine')
    edges = {edge['id']: edge for edge in part['edges'] + surface['edges']}
    reports = {mode: account(case, mode, surface, build) for mode in MODES}
    closures = [closure(surface, part, edges, reports, edge['id'], build)
                for edge in part['edges']]
    return dict(seed=case['seed'], arm=case['arm'], site=part['site'], reports=reports,
                possible=dict(zip(TRIPS, case['possible'], strict=True)), closures=closures)


def summarize(cases, mode, direction):
    counts = Counter()
    for case in cases:
        plan = case['reports'][mode]['plans'][direction]
        counts['layouts'] += 1
        counts['uses_mine'] += any(k.startswith('b_') for k in plan['legs'])
        for trial in case['closures']:
            counts['closures'] += 1
            best = trial['possible'][direction]
            hit = trial['hits'].get(mode + '-' + direction)
            if hit:
                counts['stopped'] += 1
                counts['retreat'] += hit['failed']
                counts['chart_only'] += case['reports'][mode]['observed'][trial['edge']][0] == 0
                if not hit['failed']:
                    counts['extra_s'] += hit['total'] - hit['next_plan']['seconds']
                    counts['detour'] += any(k.startswith('b_') for k in hit['next_plan']['legs'])
            later = hit['next_plan'] if hit else plan
            counts['gap'] += later['seconds'] != best
            counts['gap_after_stop'] += bool(hit) and later['seconds'] != best
            counts['unknown_trip'] += later['seconds'] is None and best is not None
    return counts


def experiment(build):
    source = v.b.load(build, 'env18', ENV18)
    controls = v.b.load(build, 'env1a', v.e.ENV1A)['evidence']
    cases = [compare(c, controls[c['seed']][c['arm']]['surface'], build) for c in source['cases']]
    totals = {mode: {k: summarize(cases, mode, k) for k in TRIPS} for mode in MODES}
    return dict(source=ENV18, cases=cases, totals=totals)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env19'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data)+'\n')
    for mode, directions in data['totals'].items():
        for direction, counts in directions.items():
            print(mode, direction, dict(counts))
