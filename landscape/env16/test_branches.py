"""Independent geometry, native yield parity, release and travel checks for ENV16."""
from collections import Counter
from hashlib import sha256
import json
from math import ceil, hypot
from pathlib import Path
import sys
import unittest

import branches as b

BUILD = b.inputs.BUILD


def topology(working, log):
    """Independent union of steps, counting cycles as redundant joins."""
    links = set()
    roots = {}
    degree = Counter()

    def root(p):
        roots.setdefault(p, p)
        while p != roots[p]:
            p = roots[p]
        return p

    def add(p, q):
        p, q = tuple(p), tuple(q)
        edge = frozenset((p, q))
        if edge in links:
            return 0
        links.add(edge)
        degree.update([p, q])
        a, z = root(p), root(q)
        roots[a] = z
        return int(a == z)

    cycles = 0
    for crew in working['crews'].values():
        path = crew['path']
        for p, q in zip(path, path[1:]):
            cycles += add(p, q)
    for work in log:
        for move in work['moves'].values():
            cycles += add(move['start'], move['end'])
    west, east = (tuple(working['nodes'][side]) for side in ('west', 'east'))
    return dict(cycles=cycles, junctions=sum(n >= 3 for n in degree.values()),
                tips=sum(n == 1 and p not in (west, east) for p, n in degree.items()),
                through=root(west) == root(east))


class Branches(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env16' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.mines = {c['seed']: c for c in cls.data['cases']}
        cls.control = b.load(BUILD, 'env1a', b.e.ENV1A)['evidence']
        cls.old = b.load(BUILD, 'env15', b.ENV15)

    def test_selection_and_stock(self):
        self.assertEqual(self.data['excluded'], self.old['excluded'])
        self.assertEqual(len(self.mines), 91)
        for old, mine in zip(self.old['cases'], self.data['cases'], strict=True):
            self.assertEqual(old['seed'], mine['seed'])
            for arm in b.e.ARMS:
                history = old[arm]['history']
                for unit, trial in mine[arm]['outcomes'].items():
                    self.assertEqual(trial['stop'], old[arm]['trials'][unit])
                    for run in trial['policies'].values():
                        count = 0
                        for ref, balance in zip(trial['stop'], run['balances'], strict=True):
                            n = balance['rounds']
                            self.assertGreaterEqual(n, count)
                            amount = history[ref['round']]['clay'] - history[4]['clay']
                            for i, work in enumerate(run['log'][:n]):
                                self.assertEqual(ref['round'], len(history)-1)
                                if i >= count:
                                    self.assertLess(amount, int(unit)*ref['requested'])
                                amount += work['clay']
                            filled = min(ref['requested'], amount//int(unit))
                            self.assertEqual(filled, balance['filled'])
                            self.assertEqual(balance['stock'], amount-filled*int(unit))
                            if n < len(run['log']):
                                self.assertEqual(filled, ref['requested'])
                            count = n
                        self.assertEqual(count, len(run['log']))

    def test_no_future_work(self):
        def rounds():
            yield dict(clay=15000)
            raise AssertionError('dug past the last outstanding request')

        mine = dict(history=[{}], trials={'10000': [
            dict(round=0, requested=6, filled=6, stock=0),
            dict(round=0, requested=12, filled=11, stock=1000)]})
        log, balances = b.orders(mine, 10000, rounds())
        self.assertEqual(len(log), 1)
        self.assertEqual([q['rounds'] for q in balances], [0, 1])
        self.assertEqual(balances[-1]['stock'], 6000)

    def test_native_score_and_site_limits(self):
        checked = 0
        for pair in b.e.iter_pairs(BUILD):
            seed = pair['seed']
            if seed not in self.mines:
                continue
            for arm in b.e.ARMS:
                site = pair[arm]
                working = self.control[seed][arm]['histories']['working']
                for crew in working['crews'].values():
                    p = list(map(tuple, crew['path']))
                    for i in range(1, len(p)-1):
                        if crew['roof_cm'][i] < 50:
                            continue
                        face = b.offer(site, p[i], b.heading(p[i-1], p[i]), b.heading(p[i], p[i+1]))
                        self.assertEqual(face['end'], p[i+1])
                        self.assertEqual(face['clay'], crew['yield_index'][i])
                        self.assertEqual(face['score'], crew['scores'][i])
                        checked += 1
                for trial in self.mines[seed][arm]['outcomes'].values():
                    for run in trial['policies'].values():
                        self.audit_moves(site, working, run['log'])
        self.assertGreater(checked, 2000)

    def audit_moves(self, site, working, log):
        spent = {k: v['length_cm'] for k, v in working['crews'].items()}
        existing = set()
        points = {}
        for crew in working['crews'].values():
            path = list(map(tuple, crew['path']))
            existing.update(frozenset(edge) for edge in zip(path, path[1:]))
            points.update({p[:2]: p for p in path})
        ends = {}
        for i, work in enumerate(log):
            fresh = {}
            for side, move in work['moves'].items():
                p, q = tuple(move['start']), tuple(move['end'])
                if i == 0:
                    crew = working['crews'][side]
                    j = crew['path'].index(list(p))
                    self.assertTrue(0 < j < len(crew['path'])-1)
                    self.assertGreaterEqual(crew['roof_cm'][j], 50)
                    prev = crew['path'][j-1]
                    self.assertEqual(sum((p[k]-prev[k])*(q[k]-p[k]) for k in (0, 1)), 0)
                else:
                    self.assertEqual(p, ends[side])
                ends[side] = q
                self.assertEqual(sorted([abs(q[k]-p[k]) for k in (0, 1)]), [0, 10])
                self.assertLessEqual(abs(q[2]-p[2]), 60)
                self.assertEqual(move['cm'], ceil(hypot(1000, q[2]-p[2])))
                grid = site['terrain']
                roof = grid['bed_cm'][q[1]//10*grid['cols'] + q[0]//10] - q[2]-200
                self.assertEqual(move['roof'], roof)
                self.assertGreaterEqual(roof, 50)
                self.assertGreater(move['score'], 0)
                self.assertEqual(points.setdefault(q[:2], q), q)
                spent[side] += move['cm']
                self.assertLessEqual(spent[side], 11000)
                key = frozenset((p, q))
                self.assertNotIn(key, existing)
                fresh[key] = move['clay']
            existing.update(fresh)
            self.assertEqual((len(fresh), sum(fresh.values())), (work['steps'], work['clay']))

    def test_topology_and_walks(self):
        for seed, pair in self.mines.items():
            for arm in b.e.ARMS:
                old = self.control[seed][arm]
                working = old['histories']['working']
                site = dict(id=old['site'], rejection=None, nodes=old['surface']['nodes'],
                            limits=b.inputs.LIMITS)
                for trial in pair[arm]['outcomes'].values():
                    for run in trial['policies'].values():
                        if not run['log']:
                            continue
                        result = b.survey(site, old, run['log'], BUILD)
                        self.assertEqual(result, run['expanded'])
                        for key, expected in topology(working, run['log']).items():
                            self.assertEqual(result[key], expected)
                        self.assertEqual(result['walk'], pair[arm]['ceiling']['walk'])
                        self.assertEqual(result['through'], pair[arm]['ceiling']['through'])

    def test_loop_examples(self):
        def cycles(arm, policy):
            return [seed for seed, pair in self.mines.items()
                    if pair[arm]['outcomes']['10000']['policies'][policy]['cycles']]
        self.assertEqual(cycles('aligned', 'richest'), [21])
        self.assertEqual(cycles('shifted', 'richest'), [21, 52, 73])
        self.assertEqual(cycles('shifted', 'nearest'), [])
        r = self.mines[21]['aligned']['outcomes']['10000']['policies']['richest']
        self.assertEqual([q['rounds'] for q in r['balances']], [0, 1, 2])
        self.assertEqual([q['filled'] for q in r['balances']], [6, 12, 16])
        west = r['log'][1]['moves']['west']
        east = r['log'][1]['moves']['east']
        self.assertEqual(west['end'], east['end'])
        self.assertNotEqual(west['start'], east['start'])
        self.assertEqual(r['log'][1]['clay'], west['clay'] + east['clay'])

    def test_spare_length(self):
        gaps = []
        uncovered = 0
        separate = []
        for seed, pair in self.mines.items():
            for arm in b.e.ARMS:
                mine = pair[arm]
                trial = mine['outcomes']['10000']
                if not trial['stop'][-1]['unfilled']:
                    continue
                crews = self.control[seed][arm]['histories']['working']['crews']
                remaining = 11000 - min(c['length_cm'] for c in crews.values())
                if remaining < 1000:
                    gaps.append(1000-remaining)
                    for crew in crews.values():
                        path = crew['path']
                        exact = sum(hypot(1000, p[2]-q[2]) for p, q in zip(path, path[1:]))
                        self.assertGreater(exact + 1000, 11000)
                elif not mine['exposed']:
                    uncovered += 1
                    for crew in crews.values():
                        if crew['length_cm'] <= 10000:
                            self.assertFalse(any(r >= 50 for r in crew['roof_cm'][1:-1]))
                else:
                    self.assertTrue(trial['policies']['richest']['log'])
                    if not mine['ceiling']['through']:
                        separate.append((seed, arm))
        self.assertEqual((len(gaps), min(gaps), max(gaps), uncovered), (122, 1, 5, 6))
        self.assertEqual(separate, [(78, 'shifted')])

    def test_both_launch_rules(self):
        for unit, totals in self.data['totals'].items():
            for arm in b.e.ARMS:
                trials = [m[arm]['outcomes'][unit] for m in self.mines.values()]
                for policy, stats in totals[arm].items():
                    runs = [t['policies'][policy] for t in trials]
                    differences = [r['balances'][-1]['filled'] - t['stop'][-1]['filled']
                                   for r, t in zip(runs, trials)]
                    self.assertGreaterEqual(min(differences), 0)
                    self.assertEqual(sum(differences), stats['loads'])
                    self.assertEqual(sum(bool(r['log']) for r in runs), stats['started'])
        trial = self.mines[88]['shifted']['outcomes']['10000']['policies']
        self.assertEqual(trial['nearest']['balances'][-1]['filled'], 14)
        self.assertEqual(trial['richest']['balances'][-1]['filled'], 15)

    def test_replay(self):
        raw = (b.inputs.canonical(b.experiment(BUILD))+'\n').encode()
        self.assertEqual(sha256(self.raw).digest(), sha256(raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
