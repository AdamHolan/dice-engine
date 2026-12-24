"""Independent accounting, geometry and travel checks for ENV17."""
from collections import Counter
from hashlib import sha256
import json
from math import ceil, hypot
from pathlib import Path
import sys
import unittest

import last_step as l

BUILD = l.inputs.BUILD
MAIN = '10000/2000/richest'


def interpolate(grid, key, x, y):
    """Reference calculation. All fractions are binary on these grid spacings."""
    w = grid['cols']
    u, v = x/grid['step_m'], y/grid['step_m']
    i, j = int(u), int(v)
    a, b = u-i, v-j
    values = grid[key]
    return sum((a if dx else 1-a)*(b if dy else 1-b)*values[(j+dy)*w+i+dx]
               for dx in (0, 1) for dy in (0, 1))


def parallel(z):
    site = dict(limits=dict(l.inputs.LIMITS, max_dig_m_per_crew=26),
                terrain=dict(cols=3, rows=2, step_m=10, bed_cm=[800]*6),
                clay=dict(cols=2, rows=2, step_m=40, richness=[80]*4,
                          bottom_cm=100, top_cm=400))
    west = [[0, 0, 150], [10, 0, 150], [20, 0, 150]]
    east = [[20, 10, z], [10, 10, z], [0, 10, z]]
    crews = {side: dict(path=path, roof_cm=[450]*3, length_cm=2000)
             for side, path in [('west', west), ('east', east)]}
    return site, dict(crews=crews)


class Contacts(unittest.TestCase):
    def test_exact_height(self):
        site, working = parallel(150)
        work = l.finish(site, working, [], 'richest', 2000)
        self.assertEqual(work['clay'], 16000)
        for move in work['moves'].values():
            self.assertEqual(move['end'], (10, 5, 150))
            self.assertEqual(move['cm'], 500)
        site, working = parallel(190)
        work = l.finish(site, working, [], 'richest', 2000)
        self.assertEqual(work['moves'], {})
        self.assertEqual(work['clay'], 0)
        self.assertEqual(work['stops'], dict(west='floor mismatch', east='floor mismatch'))

    def test_grade_and_allowance(self):
        site, working = parallel(190)
        working['crews']['west']['length_cm'] = 2101
        working['crews']['east']['length_cm'] = 2100
        self.assertFalse(l.finish(site, working, [], 'richest', 2000)['moves'])
        working['crews']['east']['length_cm'] -= 1
        move = l.finish(site, working, [], 'richest', 2000)['moves']['east']
        self.assertEqual((move['cm'], move['end'][2]), (501, 160))
        site['terrain']['bed_cm'] = [409]*6
        self.assertFalse(l.finish(site, working, [], 'richest', 2000)['moves'])


class LastStep(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env17' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.old = l.b.load(BUILD, 'env16', l.ENV16)
        cls.controls = l.b.load(BUILD, 'env1a', l.e.ENV1A)['evidence']
        cls.new = {r['seed']: r for r in cls.data['cases']}

    def test_orders(self):
        self.assertEqual(self.data['excluded'], self.old['excluded'])
        self.assertEqual(len(self.new), 91)
        for old, new in zip(self.old['cases'], self.data['cases'], strict=True):
            self.assertEqual(new['seed'], old['seed'])
            for arm in l.e.ARMS:
                self.assertEqual(len(new[arm]), 12)
                for key, run in new[arm].items():
                    unit, _, policy = key.split('/')
                    base = old[arm]['outcomes'][unit]['policies'][policy]
                    work = run['work']
                    release = next((6*i for i, r in enumerate(base['balances'], 1)
                                    if r['filled'] < 6*i), None)
                    self.assertEqual(work and work['request'], release)
                    extra = 0
                    for i, (before, after) in enumerate(zip(base['balances'], run['balances'],
                                                           strict=True), 1):
                        if 6*i == release:
                            extra = sum(m['clay'] for m in work['moves'].values())
                            self.assertEqual(extra, work['clay'])
                        available = before['filled']*int(unit)+before['stock']+extra
                        filled = min(i*6, available//int(unit))
                        self.assertEqual(after, dict(filled=filled, stock=available-int(unit)*filled))

    def test_all_steps(self):
        for pair in l.e.iter_pairs(BUILD):
            seed = pair['seed']
            if seed not in self.new:
                continue
            for arm in l.e.ARMS:
                site = pair[arm]
                working = self.controls[seed][arm]['histories']['working']
                old = next(c[arm] for c in self.old['cases'] if c['seed'] == seed)
                for key, r in self.new[seed][arm].items():
                    if not r['after']:
                        continue
                    unit, turn, policy = key.split('/')
                    base = old['outcomes'][unit]['policies'][policy]
                    log = base['log']
                    old_steps = [tuple(sorted((tuple(a), tuple(b)))) for crew in working['crews'].values()
                                 for a, b in zip(crew['path'], crew['path'][1:])]
                    old_steps.extend(tuple(sorted((tuple(m['start']), tuple(m['end']))))
                                     for day in log for m in day['moves'].values())
                    degree = Counter(p for edge in set(old_steps) for p in edge)
                    midpoints = {((a[0]+b[0])//2, (a[1]+b[1])//2) for a, b in old_steps}
                    for side, move in r['work']['moves'].items():
                        crew = working['crews'][side]
                        p, q = move['start'], move['end']
                        previous = [day['moves'][side] for day in log if side in day['moves']]
                        self.assertEqual(move['launch'], not previous)
                        if previous:
                            self.assertEqual(p, previous[-1]['end'])
                            self.assertEqual(degree[tuple(p)], 1)
                            start = previous[-1]['start']
                        else:
                            index = crew['path'].index(p)
                            self.assertTrue(0 < index < len(crew['path'])-1)
                            self.assertGreaterEqual(crew['roof_cm'][index], 50)
                            start = crew['path'][index-1]
                        dot = sum((p[i]-start[i])*(q[i]-p[i]) for i in (0, 1))
                        if move['launch']:
                            self.assertEqual(dot, 0)
                        self.assertNotIn(tuple(q[:2]), midpoints)
                        self.assertEqual(sorted(abs(q[j]-p[j]) for j in (0, 1)), [0, 5])
                        left = 11000 - crew['length_cm'] - sum(m['cm'] for m in previous)
                        self.assertEqual(left, r['work']['remaining_cm'][side])
                        self.assertLess(left, 1000)
                        self.assertLessEqual(abs(q[2]-p[2]), 30)
                        self.assertEqual(move['cm'], ceil(hypot(500, q[2]-p[2])))
                        self.assertGreaterEqual(left, move['cm'])
                        roof = interpolate(site['terrain'], 'bed_cm', *q[:2])-q[2]-200
                        self.assertGreaterEqual(roof, 50)
                        self.assertEqual(roof*2, move['roof_half_cm'])
                        seam = site['clay']
                        x, y, z = [(a+b)/2 for a, b in zip(p, q)]
                        width = min(z+200, seam['top_cm']) - max(z, seam['bottom_cm'])
                        clay = int(width*interpolate(seam, 'richness', x, y)*0.5)
                        self.assertEqual(clay, move['clay'])
                        self.assertEqual(move['score'], clay - (int(turn) if dot == 0 else 0))
                        self.assertGreater(move['score'], 0)

    def test_controls_and_topology(self):
        # A new endpoint is halfway along an unworked grid edge. Only two
        # simultaneous arrivals can change connectivity. Count on raw segments.
        for old, case in zip(self.old['cases'], self.data['cases'], strict=True):
            for arm in l.e.ARMS:
                working = self.controls[case['seed']][arm]['histories']['working']
                for key, run in case[arm].items():
                    if not run['after']:
                        continue
                    unit, _, policy = key.split('/')
                    base = old[arm]['outcomes'][unit]['policies'][policy]
                    before = base['expanded'] or old[arm]['ceiling']
                    segments = set()
                    for crew in working['crews'].values():
                        path = list(map(tuple, crew['path']))
                        segments.update(frozenset((p, q)) for p, q in zip(path, path[1:]))
                    for day in base['log'] + [run['work']]:
                        for m in day['moves'].values():
                            segments.add(frozenset((tuple(m['start']), tuple(m['end']))))
                    adj = {}
                    for edge in segments:
                        p, q = edge
                        adj.setdefault(p, set()).add(q)
                        adj.setdefault(q, set()).add(p)
                    west, east = (tuple(working['nodes'][s]) for s in ('west', 'east'))
                    seen, todo = set(), [west]
                    while todo:
                        point = todo.pop()
                        if point not in seen:
                            seen.add(point)
                            todo.extend(adj[point])
                    joined = east in seen
                    after = run['after']
                    self.assertEqual(after['through'], joined)
                    self.assertEqual(after['cycles'], len(segments)-len(adj)+(1 if joined else 2))
                    self.assertEqual(after['junctions'], sum(len(a) >= 3 for a in adj.values()))
                    self.assertEqual(after['tips'], sum(len(a) == 1 and p not in (west, east)
                                                        for p, a in adj.items()))
                    if joined == before['through']:
                        self.assertEqual(after['walk'], before['walk'])

    def test_meeting_and_directions(self):
        # Both new joins connect two formerly separate straight, level-at-contact
        # drives. Price just their prefixes plus the two 5 m links and approaches.
        for seed, key in [(29, MAIN), (27, '15000/2000/richest')]:
            site = self.controls[seed]['shifted']
            r = self.new[seed]['shifted'][key]
            moves = r['work']['moves']
            self.assertEqual(moves['east']['end'], moves['west']['end'])
            lengths = {}
            for side in moves:
                path = site['histories']['working']['crews'][side]['path']
                index = path.index(moves[side]['start'])
                delta = path[index][2] - path[0][2]
                lengths[side] = [10*index + ceil(max(0, dz)/10) + 5 for dz in (delta, -delta)]
            approaches = {}
            for edge in site['surface']['edges']:
                approaches[edge['a'], edge['b']] = edge['seconds']['foot'][0]
                approaches[edge['b'], edge['a']] = edge['seconds']['foot'][1]
            out = (approaches['yard', 'west'] + lengths['west'][0]
                   + lengths['east'][1] + approaches['east', 'pit'])
            back = (approaches['pit', 'east'] + lengths['east'][0]
                    + lengths['west'][1] + approaches['west', 'yard'])
            self.assertEqual(r['after']['walk'], [out, back])
        self.assertEqual(self.new[29]['shifted'][MAIN]['after']['walk'], [355, 363])
        self.assertFalse(self.new[29]['shifted']['10000/2000/nearest']['after']['through'])
        self.assertIsNone(self.new[27]['shifted'][MAIN]['work'])

    def test_budget_group_and_stops(self):
        short = first = dug = 0
        for old, new in zip(self.old['cases'], self.data['cases'], strict=True):
            for arm in l.e.ARMS:
                r = new[arm][MAIN]
                if not r['work']:
                    continue
                if max(old[arm]['remaining_cm'].values()) < 1000:
                    short += 1
                    self.assertTrue(r['after'])
                if r['after']:
                    dug += 1
                    first += not old[arm]['outcomes']['10000']['policies']['richest']['log']
        self.assertEqual((short, first, dug), (122, 128, 168))
        self.assertEqual(self.new[21]['aligned'][MAIN]['work']['stops'],
                         dict(west='breakthrough', east='breakthrough'))
        self.assertEqual(self.new[45]['shifted'][MAIN]['work']['stops']['east'], 'no eligible face')
        lower = self.new[45]['shifted']['10000/1000/richest']
        self.assertEqual(lower['work']['moves']['east']['clay'], 1793)

    def test_replay(self):
        raw = (l.inputs.canonical(l.experiment(BUILD))+'\n').encode()
        self.assertEqual(sha256(self.raw).digest(), sha256(raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
