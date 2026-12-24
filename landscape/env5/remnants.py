"""ENV5. How much of a flooded working can be reached from each mouth?"""
from collections import defaultdict
from fractions import Fraction
from hashlib import sha256
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env4'))
import drainage
from drainage import inputs, kiln

ENV4 = '9444c8c6fb29c295739bda697d553e5bf3bf2c12e5946fa69ba2c2f7bfa8b9c1'
COVER = kiln.workings.MIN_COVER_CM
SCALE = 10000  # integer micrometres per centimetre
MOUTHS = ('west', 'east')


def waterline(part, held_l):
    """Greatest level on a micrometre grid consistent with the ENV4 litre count."""
    edges = part['edges']
    bottom = min(p[2] for e in edges for p in e['path'])
    lip = min(part['nodes'][side][2] for side in MOUTHS)
    if not 0 <= held_l <= drainage.volume_l(edges, lip):
        raise ValueError('retained water outside basin capacity')
    if not held_l:
        return bottom
    lo, hi = bottom * SCALE, lip * SCALE
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if drainage.volume_l(edges, Fraction(mid, SCALE)) <= held_l:
            lo = mid
        else:
            hi = mid - 1
    return Fraction(lo, SCALE)


def interval(a, b, minimum):
    """Fraction of a linear segment at or above the given value, as [lo, hi]."""
    if min(a, b) >= minimum:
        return 0, 1
    if max(a, b) < minimum:
        return 0, 0
    cross = Fraction(minimum - a, b - a)
    return (cross, 1) if a < b else (0, cross)


def sections(part, roof, through):
    """Split only at ENV1 stations. Interior points remain local to the edge."""
    for e in part['edges']:
        path = e['path']
        names = [e['a'], *((e['id'], i) for i in range(1, len(path)-1)), e['b']]
        for i, (a, b) in enumerate(zip(path, path[1:])):
            length = (abs(b[0] - a[0]) + abs(b[1] - a[1])) * 100
            top = roof[tuple(a)], roof[tuple(b)]
            yield (names[i], names[i+1], a[2], b[2], length, e['width_cm'],
                   interval(*top, COVER), interval(*top, 0), e['id'] in through)


def reachable(graph, start):
    seen, todo = {start}, [start]
    while todo:
        here = todo.pop()
        for there in graph[here] - seen:
            seen.add(there)
            todo.append(there)
    return seen


def measure(segments, level, limit_cm):
    """A station at exactly the foot limit breaks connectivity even on a ridge point."""
    graph = defaultdict(set)
    pieces = []
    cutoff = level - limit_cm
    for a, b, z0, z1, length, width, cover, ceiling, through in segments:
        if max(z0, z1) <= cutoff:
            continue
        if min(z0, z1) > cutoff:
            graph[a].add(b)
            graph[b].add(a)
        # A linear segment has at most one passable piece. Associate it with
        # its higher end, even if the lower end is exactly on the cutoff.
        owner = a if z0 >= z1 else b
        lo, hi = interval(z0, z1, cutoff)
        dry_lo, dry_hi = interval(z0, z1, level)
        walk = length * (hi - lo)
        dry = length * (dry_hi - dry_lo)
        covered = length * max(0, min(dry_hi, cover[1]) - max(dry_lo, cover[0]))
        loose = length * max(0, min(dry_hi, ceiling[1]) - max(dry_lo, ceiling[0]))
        pieces.append((owner, walk, walk if through else 0, dry, covered, covered * width, loose))

    def totals(nodes):
        sums = [0] * 6
        for owner, *values in pieces:
            if owner in nodes:
                for i, value in enumerate(values):
                    sums[i] += value
        walk, main, dry, covered, area, loose = sums
        return dict(walk_mm=round(10 * walk), main_mm=round(10 * main),
                    dry_mm=round(10 * dry), covered_dry_mm=round(10 * covered),
                    covered_dry_cm2=round(area), zero_cover_dry_mm=round(10 * loose))

    west, east = (reachable(graph, side) for side in MOUTHS)
    return dict(through='east' in west, west=totals(west), east=totals(east),
                union=totals(west | east))


def analyze(site, build):
    source = inputs.make_site(site['seed'], build)
    if source['id'] != site['site']:
        raise ValueError('ENV4 site changed')
    part = kiln.workings.generate(source, build)['working']
    roof = {tuple(p): cm for crew in part['crews'].values()
            for p, cm in zip(crew['path'], crew['roof_cm'], strict=True)}
    through = site['fixed']['log'][0]['route']['trips'][0]['legs']
    segments = list(sections(part, roof, through))
    levels = {}
    measures = {}

    def snapshot(step, limit):
        held = step['held_l']
        if held not in levels:
            levels[held] = waterline(part, held)
        if (held, limit) not in measures:
            result = measure(segments, levels[held], limit)
            measures[held, limit] = dict(held_l=held, level_um=int(levels[held] * SCALE), **result)
        result = measures[held, limit]
        if result['through'] != bool(step['gallery_trips']):
            raise ValueError(f"through access disagrees with ENV4 on seed {site['seed']}")
        return result

    trials = []
    for trial in site['trials']:
        limit = trial['limit_cm']
        if drainage.basin(part, limit) != trial['basin']:
            raise ValueError('changed gallery storage')
        trials.append(dict(limit_cm=limit, **{
            policy: [snapshot(step, limit) for step in trial[policy]['log']]
            for policy in ('neglect', 'maintain')}))
    return dict(seed=site['seed'], site=site['site'], origin=site['origin'],
                fixed=snapshot(site['fixed']['log'][0], trials[0]['limit_cm']), trials=trials)


def experiment(build):
    raw = (build / 'env4' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV4:
        raise ValueError('expected the frozen ENV4 comparison')
    return dict(source=ENV4, cover_cm=COVER,
                sites=[analyze(site, build) for site in json.loads(raw)['sites']])


def table(data):
    lines = ['Final neglected interval at 30 cm. Main passage reach in metres from each mouth.',
             'Areas in square metres count dry covered floor reachable from either mouth once.',
             'seed    west    east    through    fixed    pumped    neglected']
    for site in data['sites']:
        trial = site['trials'][0]
        end = trial['neglect'][-1]
        areas = [state['union']['covered_dry_cm2'] / 10000
                 for state in (site['fixed'], trial['maintain'][-1], end)]
        lines.append(f"{site['seed']:4} {end['west']['main_mm']/1000:7.2f} "
                     f"{end['east']['main_mm']/1000:7.2f} {'yes' if end['through'] else 'no':>10}"
                     f" {areas[0]:8.2f} {areas[1]:9.2f} {areas[2]:12.2f}")
    flooded = [s for s in data['sites'] if not s['trials'][0]['neglect'][-1]['through']]
    lines.extend(['', f"Same {len(flooded)} hills closed by interval 8 at 30 cm. Floor counted once per site.",
                  "state      through  walkable m  dry m  covered dry m²  sites with any"])
    for name in ('fixed', 'maintain', 'neglect'):
        states = [s['fixed'] if name == 'fixed' else s['trials'][0][name][-1] for s in flooded]
        floors = [state['union'] for state in states]
        lines.append(f"{name:9} {sum(s['through'] for s in states):8}"
                     f" {sum(f['walk_mm'] for f in floors)/1000:11.1f}"
                     f" {sum(f['dry_mm'] for f in floors)/1000:6.1f}"
                     f" {sum(f['covered_dry_cm2'] for f in floors)/10000:15.2f}"
                     f" {sum(f['covered_dry_cm2'] > 0 for f in floors):15}")
    first = [next(x for x in s['trials'][0]['neglect'] if not x['through']) for s in flooded]
    lines.append(f"At first closure {sum(x['union']['covered_dry_cm2'] > 0 for x in first)}"
                 f" of {len(first)} still have dry covered floor.")
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else inputs.BUILD
    report = experiment(root)
    folder = root / 'env5'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(inputs.canonical(report) + '\n')
    print(table(report))
