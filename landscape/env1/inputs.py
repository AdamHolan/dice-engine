"""Shared ENV1 data only. No route, excavation or traveler decisions."""
from hashlib import sha256
import json
from pathlib import Path
import random
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import terrain

BUILD = terrain.BUILD
SEEDS = tuple(range(100))
DEMO = 42
HISTORIES = ('untouched', 'working', 'abandoned')
MIN_WIDTH_CM = {'foot': 70, 'cart': 200}
LIMITS = {'max_dig_m_per_crew': 110, 'max_grade_per_mille': 60,
          'gallery_width_cm': 130, 'gallery_height_cm': 200}


def example():
    """Fresh, mutable handoff examples. Does not require native libraries."""
    return json.loads((HERE / 'example.json').read_text())


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'), allow_nan=False)


def _ridge(f):
    """Terrain-only east-west transects. Prefer high relief and gentle outer sites."""
    bed, water, slope = f['bed'], f['water'], f['slope']
    best = None
    for y in range(8, terrain.H - 8):
        for x in range(10, terrain.W - 26):
            i = y * terrain.W + x
            j = i + 16
            yard, pit = i - 5, j + 5
            if water[yard] or water[pit] or any(water[i:j+1]):
                continue
            if abs(bed[i] - bed[j]) > 300 or bed[i+1] <= bed[i] or bed[j-1] <= bed[j]:
                continue
            rise = bed[i+8] - max(bed[i], bed[j])
            grade = max(slope[yard], slope[pit])
            if rise < 400 or grade > 18:
                continue
            rank = (rise - 20 * grade, -i)
            if best is None or rank > best:
                best = rank
    return None if best is None else -best[1]


def _band(seed, west_cm, east_cm):
    # One synthetic bed. Coarse variation is independent of roads and excavation.
    centre = (west_cm + east_cm) // 2
    step = 40
    w = (terrain.W - 1) * terrain.STEP // step + 1
    h = (terrain.H - 1) * terrain.STEP // step + 1
    rng = random.Random(f'ENV1/clay/{seed}')
    return dict(bottom_cm=centre - 150, top_cm=centre + 150, step_m=step,
                cols=w, rows=h, richness=[rng.randrange(101) for _ in range(w*h)])


def make_site(seed=DEMO, build=BUILD):
    """Reproduce one complete JSON input, including an explicit unsuitable-site result."""
    if type(seed) is not int or not 0 <= seed < 2**32:
        raise ValueError('expected uint32 terrain seed')
    raw = terrain.generate(seed, Path(build))
    f = terrain.fields(raw)
    grid = dict(version=terrain.VERSION, digest=terrain.identity(seed, raw),
                cols=terrain.W, rows=terrain.H, step_m=terrain.STEP,
                bed_cm=list(f['bed']), water=list(f['water']), travel=list(f['travel']))
    site = dict(version=1, seed=seed, terrain=grid, nodes={}, clay=None, profile_cm=[],
                limits=dict(LIMITS), rejection=None)
    i = _ridge(f)
    if i is None:
        site['rejection'] = 'no qualifying dry ridge'
    else:
        for key, offset in [('yard', -5), ('west', 0), ('east', 16), ('pit', 21)]:
            y, x = divmod(i + offset, terrain.W)
            site['nodes'][key] = [x*terrain.STEP, y*terrain.STEP, f['bed'][i+offset]]
        site['profile_cm'] = grid['bed_cm'][i-5:i+22]
        site['clay'] = _band(seed, f['bed'][i], f['bed'][i+16])
    site['id'] = 'env1-' + sha256(canonical(site).encode()).hexdigest()
    return site


def _check(condition, message):
    if not condition:
        raise ValueError(message)


def _point(p):
    return isinstance(p, list) and len(p) == 3 and all(type(v) is int for v in p)


def validate_part(site, part, kind):
    """Check A or B's interchange format. Geometry and cost models belong to the writers."""
    _check(kind in ('surface', *HISTORIES) and part['kind'] == kind, 'wrong part')
    _check(part['site'] == site['id'] and site['rejection'] is None, 'wrong or rejected site')
    surface = kind == 'surface'
    prefix = 's_' if surface else 'b_'
    required = set(site['nodes']) if surface else {'west', 'east'}
    nodes = part['nodes']
    _check(all(nodes.get(k) == site['nodes'][k] for k in required), 'anchor mismatch')
    for key, point in nodes.items():
        _check((key in required or key.startswith(prefix)) and _point(point), 'bad node')
    _check(isinstance(part['reasons'], list) and all(isinstance(x, str) and x.strip()
           for x in part['reasons']), 'bad reasons')
    _check(isinstance(part['edges'], list), 'bad edges')
    if kind == 'untouched':
        _check(not part['edges'], 'untouched rock has no workings')
    if kind in ('working', 'abandoned'):
        _check(set(part['stops']) == {'west', 'east'} and all(isinstance(x, str) and x.strip()
               for x in part['stops'].values()), 'missing crew stops')
    edges = {}
    for edge in part['edges']:
        key, a, b = edge['id'], edge['a'], edge['b']
        _check(key.startswith(prefix) and key not in edges, 'bad or duplicate edge ID')
        _check(a in nodes and b in nodes and a != b, 'bad edge endpoints')
        path = edge['path']
        _check(isinstance(path, list) and len(path) >= 2 and all(map(_point, path))
               and path[0] == nodes[a] and path[-1] == nodes[b], 'bad path')
        width = edge['width_cm']
        _check(type(width) is int and width > 0, 'bad width')
        _check(set(edge['seconds']) == set(MIN_WIDTH_CM), 'missing travel mode')
        for mode, minimum in MIN_WIDTH_CM.items():
            pair = edge['seconds'][mode]
            _check(isinstance(pair, list) and len(pair) == 2 and
                   all(v is None or (type(v) is int and 1 <= v <= 86400 and width >= minimum)
                       for v in pair), 'bad directional cost or clearance')
        edges[key] = edge
    block = part['block']
    if block is not None:
        _check(kind == 'abandoned' and block['id'] == 'staging' and block['edge'] in edges,
               'unknown obstruction')
        _check(type(block['index']) is int and 0 <= block['index'] < len(edges[block['edge']]['path']),
               'bad obstruction position')


def validate_histories(site, histories):
    _check(set(histories) == set(HISTORIES), 'expected three histories')
    for kind in HISTORIES:
        validate_part(site, histories[kind], kind)
    for name in ('nodes', 'edges', 'stops'):
        _check(histories['working'][name] == histories['abandoned'][name],
               'abandonment changed the excavation')
