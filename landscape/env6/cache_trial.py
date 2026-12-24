"""ENV6. One bundle, one observed placement, alternative dates of return."""
from collections import Counter
from fractions import Fraction
from hashlib import sha256
import json
from math import ceil, floor
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env5'))
import remnants as r

ENV5 = '168d87fad0186f9688dae58afce91ab565fed07e16c9bc728bddd6c13b76ffa4'
WIDTH_CM = 40
LENGTHS_CM = (50, 25, 100)
POLICIES = ('high', 'deep', 'surface')


def entrances(part):
    """Original ENV1 edges run inward from the two lips to their junction."""
    roof = {tuple(p): h for crew in part['crews'].values()
            for p, h in zip(crew['path'], crew['roof_cm'], strict=True)}
    result = {}
    for side in r.MOUTHS:
        edge, = (e for e in part['edges'] if e['a'] == side)
        if edge['width_cm'] < WIDTH_CM + r.inputs.MIN_WIDTH_CM['foot']:
            raise ValueError('cannot pass beside the bundle')
        result[side] = [(p[2], roof[tuple(p)]) for p in edge['path']]
    return result


def strip(profile, level_um, limit_cm):
    """Bounds in horizontal cm of the continuous dry, covered entrance strip."""
    level = Fraction(level_um, r.SCALE)
    if level - profile[-1][0] < limit_cm:
        raise ValueError('the junction must be cut off from the mouth')
    spans = []
    for i, ((z, h), (end_z, end_h)) in enumerate(zip(profile, profile[1:])):
        if end_z > z:
            raise ValueError('expected a descending entrance')
        dry = r.interval(z, end_z, level)
        cover = r.interval(h, end_h, r.COVER)
        lo, hi = max(dry[0], cover[0]), min(dry[1], cover[1])
        if lo < hi:
            spans.append(((i + lo) * 1000, (i + hi) * 1000))
    if not spans:
        return None
    if any(a[1] != b[0] for a, b in zip(spans, spans[1:])):
        raise ValueError('multiple covered strips outside this trial')
    return spans[0][0], spans[-1][1]


def floor_um(profile, cm):
    # Cardinal 10 m station spacing. A whole-centimetre location is exact in µm.
    i, offset = divmod(cm, 1000)
    z = profile[i][0]
    if not offset:
        return z * r.SCALE
    return z * r.SCALE + (profile[i+1][0] - z) * offset * (r.SCALE // 1000)


def choose(profiles, level_um, limit_cm, length_cm):
    """Only current water is visible. On a descending floor the far end wets first."""
    candidates = []
    any_strip = False
    for side, profile in profiles.items():
        span = strip(profile, level_um, limit_cm)
        if span is None:
            continue
        any_strip = True
        first, last = ceil(span[0]), floor(span[1]) - length_cm
        if first > last:
            continue
        # Endpoints suffice for both choices since the floor never rises.
        for start in (first, last):
            candidates.append(dict(side=side, start_cm=start, end_cm=start + length_cm,
                                   near_um=floor_um(profile, start),
                                   far_um=floor_um(profile, start + length_cm)))
    if not candidates:
        return ('too short' if any_strip else 'no dry cover'), {}
    high = max(candidates, key=lambda p: (p['far_um'], -p['start_cm'], p['side'] == 'west'))
    deep = max(candidates, key=lambda p: (p['start_cm'], p['far_um'], p['side'] == 'west'))
    side = high['side']
    # Control on level ground outside the high choice's mouth, at lip elevation.
    lip = floor_um(profiles[side], 0)
    surface = dict(side=side, start_cm=-length_cm, end_cm=0, near_um=lip, far_um=lip)
    return 'placed', dict(high=high, deep=deep, surface=surface)


def returns(place, observations, limit_cm):
    """Each alternative collects once. Unobserved exposure belongs to the ledger."""
    wet = blocked = None
    options = []
    for step, level_um in observations:
        depth = max(0, level_um - place['far_um'])
        near = max(0, level_um - place['near_um'])
        if depth and wet is None:
            wet = step
        reachable = depth < limit_cm * r.SCALE
        if not reachable and blocked is None:
            blocked = step
        condition = 'dry' if wet is None else 'wet'
        options.append(dict(step=step, depth_um=depth, near_depth_um=near,
                            outcome=condition if reachable else 'left',
                            pull=condition if near < limit_cm * r.SCALE else 'left'))
    return dict(place=place, first_wet=wet, first_blocked=blocked, options=options)


def trial(profiles, history, limit_cm, length_cm):
    row = dict(limit_cm=limit_cm, length_cm=length_cm)
    for i, state in enumerate(history):
        if state['through']:
            continue
        status, places = choose(profiles, state['level_um'], limit_cm, length_cm)
        levels = [(j, s['level_um']) for j, s in enumerate(history[i:], i+1)]
        return dict(row, status=status, deposited_at=i+1 if places else None, closure=i+1,
                    cases={k: returns(p, levels, limit_cm) for k, p in places.items()})
    return dict(row, status='no closure', closure=None, deposited_at=None, cases={})


def experiment(build):
    raw = (build / 'env5' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV5:
        raise ValueError('expected the frozen ENV5 ledger')
    rows = []
    for site in json.loads(raw)['sites']:
        terrain = r.inputs.make_site(site['seed'], build)
        if terrain['id'] != site['site']:
            raise ValueError('site mismatch')
        profiles = entrances(r.kiln.workings.generate(terrain, build)['working'])
        trials = [trial(profiles, t['neglect'], t['limit_cm'], length)
                  for t in site['trials'] for length in LENGTHS_CM]
        rows.append(dict(seed=site['seed'], site=site['site'], trials=trials))
    return dict(source=ENV5, width_cm=WIDTH_CM, cover_cm=r.COVER, sites=rows)


def table(data):
    primary = [(s['seed'], s['trials'][0]) for s in data['sites']]
    counts = Counter(t['status'] for _, t in primary)
    lines = ['50 cm bundle, 30 cm walking cutoff | ' +
             ' | '.join(f'{n} {k}' for k, n in sorted(counts.items())),
             'From first closure to interval 8. D dry recovery, W wet recovery, L left behind.',
             'seed  step   high choice            deep choice            surface']
    for seed, row in primary:
        if not row['cases']:
            continue
        cells = []
        for policy in POLICIES:
            case = row['cases'][policy]
            p = case['place']
            trace = ''.join(a['outcome'][0].upper() for a in case['options'])
            cells.append(f"{p['side']} {p['start_cm']/100:6.2f} m {trace}")
        lines.append(f"{seed:4} {row['closure']:5}   " + '    '.join(cells))
    placed = [row['cases'] for _, row in primary if row['cases']]
    lines.extend(['', f'Bundles left at interval 8 on the same {len(placed)} sites.',
                  'Return-only cutoff (whole pack)     20 cm   30 cm   40 cm    pull at 30 cm'])
    for policy in POLICIES:
        ends = [pair[policy]['options'][-1] for pair in placed]
        counts = [sum(end['depth_um'] >= limit*r.SCALE for end in ends) for limit in (20, 30, 40)]
        lines.append(f"{policy:32}" + ''.join(f"{n:8}" for n in counts)
                     + f"{sum(end['pull'] == 'left' for end in ends):17}")
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else r.inputs.BUILD
    data = experiment(root)
    folder = root / 'env6'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(r.inputs.canonical(data) + '\n')
    print(table(data))
