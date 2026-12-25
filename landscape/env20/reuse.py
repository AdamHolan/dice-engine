"""ENV20. Directly addressable tool-rack histories for a pinned experiment."""
from collections import Counter
import ctypes as c
from hashlib import sha256
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env19'))
import reports as r
from reports import inputs, v
from history import encode, observe, SOCKETS, ENV19, STEPS

N = 24
BUDGETS = (240, 180, 360)
FACE, EXIT, BLOCK, TIME, EXHAUSTED = range(5)
Byte = c.c_uint8
Mine = Byte * 3 * 4 * N


class Trip(c.Structure):
    _fields_ = [('seconds', c.c_uint16), ('reason', Byte), ('count', Byte), ('path', Byte*N)]

    @property
    def face(self):
        return self.path[self.count-1] if self.reason == FACE else 0


def load(build):
    fn = c.CDLL(str(build / 'env20/reuse.so')).carry
    fn.argtypes = [c.POINTER(Mine), c.POINTER(Byte), c.c_uint, c.c_uint, c.c_uint, c.POINTER(Trip)]
    fn.restype = c.c_int
    return fn


def sites(build):
    visits = v.b.load(build, 'env18', r.ENV18)['cases']
    reports = v.b.load(build, 'env19', ENV19)['cases']
    for site, record in zip(visits, reports, strict=True):
        if any(site[k] != record[k] for k in ('seed', 'arm', 'site')):
            raise ValueError('history mismatch')
        yield site, record


def graph(part):
    names = ['west', 'east'] + [f'b_station_{i}' for i in range(2, len(part['nodes']))]
    if len(names) > N or set(names) != part['nodes'].keys() or len(part['edges']) > STEPS:
        raise ValueError('unsupported graph')
    ids = {tuple(part['nodes'][name]): i for i, name in enumerate(names)}
    if len(ids) != len(names):
        raise ValueError('ambiguous station')
    mine = Mine()
    for i, edge in enumerate(part['edges']):
        if edge['id'] != f'b_step_{i}':
            raise ValueError('unexpected step order')
        for side, cost in enumerate(edge['seconds']['foot']):
            p, q = map(tuple, reversed(edge['path']) if side else edge['path'])
            dx, dy = q[0]-p[0], q[1]-p[1]
            span = abs(dx)+abs(dy)
            if not span or (dx and dy) or type(cost) is not int or not 0 < cost <= 255:
                raise ValueError('invalid step')
            direction = v.b.DIRECTIONS.index((dx//span, dy//span))
            leg = mine[ids[p]][direction]
            if leg[1]:
                raise ValueError('overlapping steps')
            leg[:] = ids[q], cost, i
    return mine, ids


def guide(part, ids, known, budget):
    """Cheapest apparent blind end in the report. Nothing about later closures."""
    exits = v.passages(part)
    west, east = (tuple(part['nodes'][k]) for k in ('west', 'east'))
    choices = []
    for p, (cost, route) in v.paths(exits, west, known).items():
        if p in (west, east) or east in route:
            continue
        if sum(key in known for key, _, _ in exits[p].values()) != 1:
            continue
        total = cost + sum(exits[a][b][2] for a, b in zip(route, route[1:]))
        if total <= budget:
            choices.append((total, route))
    return tuple(ids[p] for p in min(choices)[1][1:]) if choices else ()


def carry(fn, mine, path, blocked, budget):
    if (not 0 <= budget <= 65535 or not 0 <= blocked <= N or len(path) >= N
            or any(not 0 < station < N for station in path)):
        raise ValueError('invalid carry')
    out = Trip()
    if not fn(mine, (Byte*len(path))(*path), len(path), blocked, budget, out):
        raise ValueError('invalid carry')
    return out


def experiment(build):
    fn = load(build)
    totals, rows = {}, []
    for site, record in sites(build):
        part = site['mine']
        mine, ids = graph(part)
        if [row['edge'] for row in record['closures']] != [e['id'] for e in part['edges']]:
            raise ValueError('closure order mismatch')
        known = record['reports']['survey']['observed']
        for budget in BUDGETS:
            group = []
            path = guide(part, ids, known, budget)
            for i in range(len(part['edges'])+1):
                block = i-1 if i else N
                pair = [carry(fn, mine, route, block, budget) for route in ((), path)]
                counts = totals.setdefault((budget, bool(i)), Counter())
                a, b = pair
                counts['cases'] += 1
                counts['guided'] += bool(path)
                counts['blank'] += bool(a.face)
                counts['report'] += bool(b.face)
                counts['gain'] += bool(b.face and not a.face)
                counts['loss'] += bool(a.face and not b.face)
                counts['moved'] += bool(a.face and b.face and a.face != b.face)
                counts['found'] += observe(b.face, True, a.face, 7) == SOCKETS
                counts['blocked'] += b.reason == BLOCK
                if budget == BUDGETS[0]:
                    group.append((a.face, b.face))
            if group:
                rows.append(group)
    return rows, totals


if __name__ == '__main__':
    root = inputs.BUILD
    changes, results = experiment(root)
    (root / 'env20/results.bin').write_bytes(encode(changes, True))
    for key, counts in results.items():
        print(key, dict(counts))
