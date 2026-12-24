"""ENV15. Stop independent clay drives when the current order is filled."""
from collections import Counter
from hashlib import sha256
from itertools import islice
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env1a'))
import geometry
from pairs import baseline, inputs, iter_pairs

workings = baseline.workings
ENV1A = 'd4dbd6731466cbb8d76dcfcafdbf1467ae7f99386ecff35d950647e553d18ad1'
START = 4
ORDERS = (6, 6, 6)
LOADS = (10000, 5000, 15000)  # raw yield index per load
ARMS = ('aligned', 'shifted')
PAUSED = 'Paused after this round'


def advance(plans, reasons, site, n):
    """Rebuild a native prefix. Neither crew sees the other crew's destination."""
    drives = {k: path[:n+1] for k, path in plans.items()}
    stops = {k: reasons[k] if len(path) <= n+1 else PAUSED
             for k, path in plans.items()}
    done = workings._excavate(drives, stops)
    nodes = {side: list(site['nodes'][side]) for side in workings.CREWS}
    part = dict(site=site['id'], kind='working', nodes=nodes, edges=[], block=None,
                reasons=[], stops=stops, crews={})
    workings._graph(part, done, site['limits'])
    inputs.validate_part(site, part, 'working')
    return done, part


def production(drives):
    """Charge each crew its own advance. Count the clay and void only once."""
    segments = {}
    attempts = 0
    for path in drives.values():
        for a, b in zip(path, path[1:]):
            edge = tuple(sorted((a.point(), b.point())))
            item = (b.length, b.clay)
            if segments.setdefault(edge, item) != item:
                raise ValueError('inconsistent estimates for the same station exchange')
            attempts += 1
    return dict(steps=len(segments), duplicate=attempts-len(segments),
                length_cm=sum(v[0] for v in segments.values()),
                clay=sum(v[1] for v in segments.values()))


def frames(site, control, build):
    """Expose completed rounds in order, including the full ENV1a stopping control."""
    if site['id'] != control['site']:
        raise ValueError('placement differs from ENV1a')
    plans, reasons = workings._plans(site, build)
    last = control['histories']['working']
    land = control['surface']
    inputs.validate_part(site, land, 'surface')
    inputs.validate_histories(site, control['histories'])
    street = [a['chosen']['seconds'] for a in control['phases']['untouched']['answers'][::3]]
    history = []
    for n in range(max(map(len, plans.values()))):
        done, part = advance(plans, reasons, site, n)
        shape = geometry.measure(part)
        through = bool(shape['through'])
        # A fresh survey of the active workings, before abandonment or staging.
        seen = [dict(id='survey', at_s=0, kind='inspect', actor='walker',
                     edges=[e['id'] for e in part['edges']])]
        trips = baseline.travel.compare(land, part, seen, baseline.QUERIES[::3], build)
        walk = [a['chosen']['seconds'] for a in trips]
        effects = [baseline.outcome(a, b) for a, b in zip(street, walk, strict=True)]
        tails = [len(p)-1 for p in shape['blind']] if through else []
        changes = {k: list(path[-1].point()) for k, path in done.items() if len(path) == n+1}
        history.append(dict(round=n, stations=changes, stops=part['stops'], **production(done),
                            through=through, turns=len(shape['turns']), tails=tails,
                            walk=walk, effects=effects))
        if PAUSED not in part['stops'].values():
            break
    if part != last or walk != [a['chosen']['seconds'] for a in
                                control['phases']['working']['answers'][::3]]:
        raise ValueError('full drive differs from ENV1a')
    return history


def fulfill(history, orders, unit):
    """Only completed rounds and the current request determine when to pause."""
    if type(unit) is not int or unit <= 0:
        raise ValueError('positive clay index required')
    rounds = iter(history)
    initial = list(islice(rounds, START+1))
    current = initial[-1]
    committed = current['clay']
    requested = 0
    for loads in orders:
        if type(loads) is not int or loads <= 0:
            raise ValueError('positive whole loads required')
        requested += loads
        while current['clay'] - committed < unit*requested:
            new = next(rounds, None)
            if new is None:
                break
            current = new
        produced = current['clay'] - committed
        filled = min(requested, produced // unit)
        yield dict(round=current['round'], requested=requested, filled=filled,
                   unfilled=requested-filled, stock=produced-unit*filled)


def dig(site, control, build):
    history = frames(site, control, build)
    return dict(site=site['id'], start=min(START, len(history)-1), history=history,
                trials={str(unit): list(fulfill(history, ORDERS, unit)) for unit in LOADS})


def summarize(cases, arm, unit):
    totals = {key: Counter() for key in ('start', 'short', 'twice', 'sustained', 'ceiling')}
    for case in cases:
        mine = case[arm]
        history = mine['history']
        start = history[mine['start']]
        trials = mine['trials'][str(unit)]
        stages = [start] + [history[r['round']] for r in trials] + [history[-1]]
        for key, stage in zip(totals, stages, strict=True):
            counts = totals[key]
            counts['extended'] += stage['steps'] > start['steps']
            counts['added_m'] += 10*(stage['steps'] - start['steps'])
            counts['duplicate'] += stage['duplicate']
            counts['linked'] += stage['through']
            counts['bent'] += stage['turns'] > 0
            counts['tailed'] += bool(stage['tails'])
            counts['tail_m'] += sum(stage['tails'])*10
            for side, outcome in zip(('out', 'back'), stage['effects'], strict=True):
                counts[side+'_faster'] += outcome == 'faster'
                counts[side+'_first'] += outcome == 'opened'
        for key, order in zip(('short', 'twice', 'sustained'), trials, strict=True):
            totals[key]['complete'] += order['unfilled'] == 0
            totals[key]['missing'] += order['unfilled']
    return totals


def investigate(cases):
    # Diagnostic chosen after the first comparison. The 16-step aligned
    # span first permits simultaneous breakthrough at round eight.
    output, paired, triggers = {}, {}, {}
    unit = LOADS[0]
    for arm in ARMS:
        totals = Counter()
        triggers[arm] = {}
        for case in cases:
            mine = case[arm]
            history = mine['history']
            initial = history[mine['start']]['clay']
            at_eight = history[min(8, len(history)-1)]
            totals['round8_loads'] += min(sum(ORDERS), (at_eight['clay']-initial)//unit)
            totals['final_loads'] += mine['trials'][str(unit)][-1]['filled']
            totals['stopped_at_eight'] += history[-1]['round'] == 8
            if history[-1]['through']:
                before = next(h for h in reversed(history) if not h['through'])
                # One more whole load than the crew could supply before contact.
                triggers[arm][str(case['seed'])] = (before['clay']-initial)//unit + 1
        output[arm] = totals
    for case in cases:
        a, b = (case[k] for k in ARMS)
        tag = '/'.join('joined' if m['history'][-1]['through'] else 'separate' for m in (a, b))
        group = paired.setdefault(tag, Counter())
        group['pairs'] += 1
        delta = b['trials'][str(unit)][-1]['filled'] - a['trials'][str(unit)][-1]['filled']
        group['more'] += delta > 0
        group['less'] += delta < 0
        group['shifted_minus_aligned'] += delta
    return dict(output=output, contacts=paired, first_load_for_contact=triggers)


def experiment(build):
    raw = (build / 'env1a' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV1A:
        raise ValueError('expected the frozen ENV1a comparison')
    data = json.loads(raw)
    cases, excluded = [], []
    for pair, controls in zip(iter_pairs(build), data['evidence'], strict=True):
        seed = pair['seed']
        for arm in ARMS:
            site = pair[arm]
            if site['id'] != controls[arm]['site']:
                raise ValueError('unexpected site in comparison')
            if site['rejection']:
                excluded.append(dict(seed=seed, arm=arm, reason=site['rejection']))
                break
        else:
            cases.append(dict(seed=seed, **{a: dig(pair[a], controls[a], build) for a in ARMS}))
    totals = {str(u): {a: summarize(cases, a, u) for a in ARMS} for u in LOADS}
    return dict(source=ENV1A, orders=list(ORDERS), start=START, excluded=excluded,
                cases=cases, totals=totals, diagnostic=investigate(cases))


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else inputs.BUILD
    data = experiment(root)
    folder = root / 'env15'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(data) + '\n')
    print('index  layout    stage       added m   linked  useful  tails  filled  missing')
    for unit, placements in data['totals'].items():
        for arm, stages in placements.items():
            for stage, c in stages.items():
                print(f"{unit:5}  {arm:9} {stage:10} {c['added_m']:8} {c['linked']:8}"
                      f" {c['out_faster']+c['out_first']:7} {c['tailed']:6}"
                      f" {c.get('complete','-'):>7} {c.get('missing','-'):>8}")
