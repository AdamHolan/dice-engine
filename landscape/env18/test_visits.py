"""Independent path, evidence, cost and replay checks for ENV18."""
from hashlib import sha256
import json
from math import inf
import unittest

import visits as v

BUILD = v.inputs.BUILD
DIGEST = '7788fab7135b8d12f24d9c83c64b750e6f74951adaeabf49a6eda1da2ebc0c9b'


def distances(edges, start, slot=0):
    """Relax directed legs by name, independently of the visitor's station paths."""
    d = {start: 0}
    changed = True
    while changed:
        changed = False
        for edge in edges:
            a, b = edge['a'], edge['b']
            for p, q, cost in [(a, b, edge['seconds']['foot'][slot]),
                               (b, a, edge['seconds']['foot'][1-slot])]:
                if cost and p in d and d[p]+cost < d.get(q, inf):
                    d[q] = d[p]+cost
                    changed = True
    return d


class Choices(unittest.TestCase):
    def test_one_step_and_private_memory(self):
        west, junction, east, side = (0, 0, 0), (10, 0, 0), (20, 0, 0), (10, 5, 0)
        graph = {west: {junction: ('entry', 8, 12)},
                 junction: {west: ('entry', 12, 8), east: ('drive', 10, 11), side: ('cut', 5, 5)},
                 side: {junction: ('cut', 5, 5)}, east: {junction: ('drive', 11, 10)}}
        self.assertFalse(v.visit(graph, west, set(), set(), 19, 0)['steps'])
        self.assertEqual(v.visit(graph, west, set(), set(), 20, 0)['steps'], ['entry']*2)
        first = v.visit(graph, west, set(), set(), 41, 0)
        self.assertEqual(first['steps'], ['entry', 'drive', 'drive', 'entry'])
        self.assertEqual(first['openings'], ['cut'])
        chart = {'entry', 'drive'}
        second = v.visit(graph, west, set(), set(first['walked']), 41, 0)
        mapped = v.visit(graph, west, chart, set(), 41, 0)
        self.assertEqual(second['steps'], mapped['steps'])
        self.assertEqual(second['walked'], ['cut', 'drive', 'entry'])
        self.assertEqual(mapped['walked'], ['cut', 'entry'])
        self.assertEqual(chart, {'entry', 'drive'})
        # Add an unseen continuation behind an untried opening. No earlier choice changes.
        far = (10, 10, 0)
        graph[side][far] = 'hidden', 5, 5
        graph[far] = {side: ('hidden', 5, 5)}
        self.assertEqual(first, v.visit(graph, west, set(), set(), 41, 0))


class Visits(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env18/results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.cases = cls.data['cases']
        cls.controls = v.b.load(BUILD, 'env1a', v.e.ENV1A)['evidence']

    def test_old_survey(self):
        self.assertEqual(len(self.cases), 182)
        self.assertEqual(len({(c['seed'], c['arm']) for c in self.cases}), 182)
        for case in self.cases:
            control = self.controls[case['seed']][case['arm']]
            self.assertEqual(case['site'], control['site'])
            old = set()
            for crew in control['histories']['working']['crews'].values():
                path = list(map(tuple, crew['path']))
                old.update(frozenset(pair) for pair in zip(path, path[1:]))
            recorded = {frozenset(map(tuple, edge['path'])) for edge in case['mine']['edges']
                        if edge['id'] in case['chart']}
            self.assertEqual(old, recorded)

    def test_bounds(self):
        for case in self.cases:
            edges = case['mine']['edges']
            out, back = distances(edges, 'west'), distances(edges, 'west', 1)
            minimum = case['minimum_s']
            self.assertEqual(minimum['east'], out['east']+back['east'] if 'east' in out else None)
            costs = {}
            for edge in edges:
                a, b = edge['a'], edge['b']
                if a in out:
                    ab, ba = edge['seconds']['foot']
                    costs[edge['id']] = min(out[a]+ab+back[b], out[b]+ba+back[a])
            self.assertEqual(costs, minimum['steps'])

    def test_physical_replay(self):
        for case in self.cases:
            edges = {e['id']: e for e in case['mine']['edges']}
            for trial, modes in case['runs'].items():
                budget = v.TRIALS[trial][0]
                for days in modes.values():
                    walked, seen = set(), {'west'}
                    for day in days:
                        here, time = 'west', 0
                        previous = walked.copy()
                        for key in day['steps']:
                            edge = edges[key]
                            a, b = edge['a'], edge['b']
                            self.assertIn(here, (a, b))
                            time += edge['seconds']['foot'][int(here == b)]
                            here = b if here == a else a
                            seen.add(here)
                            walked.add(key)
                            self.assertLessEqual(case['minimum_s']['steps'][key], budget)
                        self.assertEqual(here, 'west')
                        self.assertEqual(time, day['seconds'])
                        self.assertLessEqual(time, budget)
                        self.assertEqual(sorted(walked), day['walked'])
                        self.assertEqual('east' in seen, day['reached_east'])
                        self.assertEqual(len(walked-previous-set(case['chart'])), day['new_side_steps'])
                        noticed = {k for k, edge in edges.items() if {edge['a'], edge['b']} & seen}
                        self.assertEqual(sorted(noticed - walked), day['openings'])
                    if trial == '480':
                        self.assertEqual(walked, case['minimum_s']['steps'].keys())
                        self.assertFalse(days[1]['steps'])

    def test_route_evidence(self):
        for case in self.cases:
            land = self.controls[case['seed']][case['arm']]['surface']['edges']
            mine = case['mine']['edges']
            for modes in case['runs'].values():
                for mode, days in modes.items():
                    for day in days:
                        known = set(day['walked'])
                        if mode == 'survey':
                            known.update(case['chart'])
                        allowed = [e for e in mine if e['id'] in known]
                        self.assertEqual('east' in distances(allowed, 'west'), day['known_through'])
                        trips = [distances(land + allowed, a).get(b)
                                 for a, b in [('yard', 'pit'), ('pit', 'yard')]]
                        self.assertEqual(trips, day['walk'])

    def test_shortcut_without_touching_east(self):
        case = next(c for c in self.cases if c['seed'] == 29 and c['arm'] == 'shifted')
        self.assertEqual(case['minimum_s']['east'], 361)
        self.assertFalse(case['prior_through'])
        self.assertEqual(case['surveyed'], [657, 665])
        for mode, days in case['runs']['360'].items():
            self.assertEqual(days[0]['new_side_steps'], 2)
            for day in days:
                self.assertFalse(day['reached_east'])
                self.assertEqual(day['known_through'], mode == 'survey')
                self.assertEqual(day['walk'], [355, 363] if mode == 'survey' else case['street'])

    def test_missed_east(self):
        # Diagnostic third outing only for individually feasible east trips missed twice.
        misses = {'blank': [], 'survey': []}
        for case in self.cases:
            best = case['minimum_s']['east']
            if best is None or best > 360:
                continue
            for mode, days in case['runs']['360'].items():
                if not days[1]['reached_east']:
                    misses[mode].append((case['arm'], case['seed']))
                    part = case['mine']
                    chart = set(case['chart']) if mode == 'survey' else set()
                    third = v.visit(v.passages(part), tuple(part['nodes']['west']), chart,
                                    set(days[1]['walked']), 360, 0)
                    self.assertEqual(third['seconds'], best)
                    known = [e for e in part['edges'] if e['id'] in third['walked']]
                    self.assertIn('east', distances(known, 'west'))
        self.assertEqual(misses['blank'], [('shifted', 21), ('shifted', 73)])
        self.assertEqual(len(misses['survey']), 8)

    def test_sensitivity(self):
        totals = self.data['totals']
        self.assertEqual(sum(c['prior_through'] for c in self.cases), 48)
        self.assertEqual(sum(c['surveyed'] != c['street'] for c in self.cases), 45)
        for mode, expected in [('blank', [(132, 41, 39), (325, 41, 39)]),
                               ('survey', [(319, 4, 46), (339, 35, 46)])]:
            main = totals['360'][mode]
            self.assertEqual([(t['walked_side'], t['reached_east'], t['useful']) for t in main],
                             expected)
            self.assertEqual(main[0]['over_budget'], 7)
            self.assertEqual(main[0]['east_in_budget'], 43)
            self.assertEqual(totals['240'][mode][1]['reached_east'], 0)
            self.assertEqual(totals['480'][mode][0]['walked_side'], 358)
            self.assertEqual(totals['360-south'][mode][0]['walked_side'], 323)

    def test_replay(self):
        self.assertEqual(sha256(self.raw).hexdigest(), DIGEST)
        self.assertEqual((v.inputs.canonical(v.experiment(BUILD))+'\n').encode(), self.raw)


if __name__ == '__main__':
    unittest.main()
