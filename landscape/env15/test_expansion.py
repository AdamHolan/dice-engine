"""Audit cumulative orders and geometry from the frozen crews, independently of the runner."""
from hashlib import sha256
import json
from math import ceil, hypot
from pathlib import Path
import sys
import unittest

import expansion as e

BUILD = e.inputs.BUILD


def trace(working, n):
    """Truncate actual ENV1a crew logs, then count undirected physical segments."""
    vertices = []
    segments = {}
    attempts = 0
    for crew in working['crews'].values():
        path = list(map(tuple, crew['path'][:n+1]))
        vertices.append(set(path))
        for i, (a, b) in enumerate(zip(path, path[1:])):
            key = frozenset((a, b))
            segments[key] = (ceil(hypot(1000, b[2]-a[2])), crew['yield_index'][i])
            attempts += 1
    return vertices[0] & vertices[1], segments, attempts


class Orders(unittest.TestCase):
    def test_release_and_stock(self):
        def history():
            for n in range(6):
                yield dict(round=n, clay=100*n)
            raise AssertionError('read the next round before the next order required it')

        def orders():
            yield 6
            yield 4
            raise AssertionError('looked at an unreleased request')

        series = e.fulfill(history(), orders(), 10)
        self.assertEqual(next(series), dict(round=5, requested=6, filled=6, stock=40, unfilled=0))
        self.assertEqual(next(series), dict(round=5, requested=10, filled=10, stock=0, unfilled=0))

    def test_exhaustion(self):
        history = [dict(round=0, clay=0), dict(round=1, clay=9999)]
        self.assertEqual(list(e.fulfill(history, (6, 6), 1))[-1],
                         dict(round=1, requested=12, filled=0, stock=0, unfilled=12))
        for order, unit in [(1, 0), (None, 10), (-1, 5), (True, 10)]:
            with self.assertRaises(ValueError):
                next(e.fulfill(history, [order], unit))


class Expansion(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env15' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.refs = json.loads((BUILD / 'env1a' / 'results.json').read_bytes())
        cls.cases = {r['seed']: r for r in cls.data['cases']}

    def test_pairs_and_exclusions(self):
        self.assertEqual(len(self.data['cases']), 91)
        self.assertEqual(sorted(self.cases), [r['seed'] for r in self.refs['cases']
                                              if r['changed_links'] is not None])
        self.assertEqual([r['seed'] for r in self.data['excluded'] if r['arm'] == 'aligned'],
                         [9, 44, 57, 58])
        self.assertEqual([r['seed'] for r in self.data['excluded'] if r['arm'] == 'shifted'],
                         [24, 33, 37, 70, 77])

    def test_every_native_prefix(self):
        for seed, pair in self.cases.items():
            for arm in e.ARMS:
                mine = pair[arm]
                control = self.refs['evidence'][seed][arm]
                self.assertEqual(mine['site'], control['site'])
                full = control['histories']['working']
                final = self.refs['cases'][seed][arm]['geometry']
                paths = {'west': [], 'east': []}
                history = mine['history']
                self.assertEqual(len(history), max(len(c['path']) for c in full['crews'].values()))
                for i, h in enumerate(history):
                    self.assertEqual(i, h['round'])
                    for side, point in h['stations'].items():
                        paths[side].append(point)
                    for side, crew in full['crews'].items():
                        self.assertEqual(paths[side], crew['path'][:i+1])
                    contacts, segments, attempts = trace(full, i)
                    self.assertEqual(h['through'], bool(contacts))
                    self.assertEqual(h['steps'], len(segments))
                    self.assertEqual(h['duplicate'], attempts-len(segments))
                    self.assertEqual(h['clay'], sum(v[1] for v in segments.values()))
                    self.assertEqual(h['length_cm'], sum(v[0] for v in segments.values()))
                    if not contacts:
                        self.assertEqual(h['effects'], ['unchanged' if t else 'unreachable'
                                                       for t in h['walk']])
                        self.assertFalse(h['tails'])
                    else:
                        self.assertEqual(h['turns'], len(final['turns']))
                        self.assertEqual(h['steps'], len(final['through'])-1 + sum(h['tails']))
                        self.assertEqual(h['walk'], history[-1]['walk'])
                self.assertEqual(history[-1]['stops'], full['stops'])
                if final['through']:
                    self.assertEqual(history[-1]['tails'], [len(path)-1 for path in final['blind']])

    def test_all_thresholds(self):
        for pair in self.cases.values():
            for arm in e.ARMS:
                mine = pair[arm]
                history = mine['history']
                self.assertEqual(mine['start'], 4)
                initial = history[4]['clay']
                for unit, stages in mine['trials'].items():
                    for i, stage in enumerate(stages, 1):
                        n = stage['round']
                        demand = 6*i
                        offered = history[n]['clay'] - initial
                        self.assertEqual(stage['requested'], demand)
                        self.assertEqual(stage['filled'], min(demand, offered//int(unit)))
                        self.assertEqual(stage['unfilled'], demand-stage['filled'])
                        self.assertEqual(offered, stage['filled']*int(unit) + stage['stock'])
                        self.assertLess(history[n-1]['clay']-initial, int(unit)*demand)
                        if stage['unfilled']:
                            self.assertEqual(n, len(history)-1)
                    lump = next(e.fulfill(history, (18,), int(unit)))
                    self.assertEqual(lump, stages[-1])

    def test_shared_step_and_tail(self):
        mine = self.cases[22]['shifted']
        h = mine['history'][-1]
        self.assertEqual((h['round'], h['steps'], h['duplicate']), (9, 17, 1))
        self.assertEqual(h['clay']-mine['history'][4]['clay'], 86274)
        self.assertEqual(mine['trials']['10000'][-1]['filled'], 8)
        mine = self.cases[21]['shifted']
        stages = [mine['history'][a['round']] for a in mine['trials']['10000']]
        self.assertEqual([h['tails'] for h in stages], [[], [1], [2]])
        self.assertEqual(stages[1]['walk'], stages[2]['walk'])

    def test_breakthrough_thresholds(self):
        checks = self.data['diagnostic']
        for arm in e.ARMS:
            for seed, amount in checks['first_load_for_contact'][arm].items():
                hist = self.cases[int(seed)][arm]['history']
                for target in (amount-1, amount):
                    n = next(e.fulfill(hist, [target], 10000))['round']
                    self.assertEqual(hist[n]['through'], target == amount)

    def test_paired_production(self):
        for arm, expected in [('aligned', (746, 994, 36)), ('shifted', (736, 1146, 0))]:
            early = final = ended = 0
            for seed, pair in self.cases.items():
                working = self.refs['evidence'][seed][arm]['histories']['working']

                def clay(n):
                    return sum(v[1] for v in trace(working, n)[1].values())

                early += min(18, (clay(8)-clay(4))//10000)
                final += min(18, (clay(11)-clay(4))//10000)
                ended += all(len(c['path']) == 9 for c in working['crews'].values())
                mine = pair[arm]
                self.assertEqual(mine['trials']['10000'][-1]['round'], len(mine['history'])-1)
            self.assertEqual((early, final, ended), expected)
            self.assertEqual(self.data['diagnostic']['output'][arm],
                             dict(round8_loads=early, final_loads=final, stopped_at_eight=ended))

    def test_walk_effect_and_fulfillment(self):
        for arm, expected in [('aligned', (12, 38, 3)), ('shifted', (0, 7, 7))]:
            short = sustained = complete = 0
            for seed, pair in self.cases.items():
                mine = pair[arm]
                history = mine['history']
                trial = mine['trials']['10000']
                n = trial[0]['round']
                for h in history:
                    self.assertEqual(h['effects'][0], h['effects'][1])
                    if h['through']:
                        self.assertEqual(h['effects'], [r['effect'] for r in
                                                       self.refs['evidence'][seed][arm]['comparison']])
                short += history[n]['effects'][0] in ('opened', 'faster')
                sustained += history[-1]['effects'][0] in ('opened', 'faster')
                if not trial[-1]['unfilled']:
                    complete += 1
                    self.assertFalse(history[-1]['through'])
            self.assertEqual((short, sustained, complete), expected)

    def test_replay(self):
        raw = (e.inputs.canonical(e.experiment(BUILD))+'\n').encode()
        self.assertEqual(sha256(raw).digest(), sha256(self.raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
