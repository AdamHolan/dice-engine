"""ENV19. Check ground truth, receipt dates and directed journeys independently."""
from collections import defaultdict
from hashlib import sha256
from heapq import heappop, heappush
import json
import unittest

import reports as r

BUILD = r.inputs.BUILD
DIGEST = '1df4507d1be7f53dcf3d5c2ac43603a51a9fe9b6ae1c0c4aad370ee61387381c'


def routes(edges, allowed, start):
    links = defaultdict(list)
    for key in allowed:
        edge = edges[key]
        a, b = edge['a'], edge['b']
        out, back = edge['seconds']['foot']
        links[a].append((out, b))
        links[b].append((back, a))
    queue, times = [(0, start)], {}
    while queue:
        cost, p = heappop(queue)
        if p not in times:
            times[p] = cost
            for dt, q in links[p]:
                if q not in times:
                    heappush(queue, (cost+dt, q))
    return times


def replay(edges, start, legs):
    p, cost = start, 0
    for key in legs:
        edge = edges[key]
        side = [edge['a'], edge['b']].index(p)
        cost += edge['seconds']['foot'][side]
        p = edge['a'] if side else edge['b']
    return p, cost


class Dates(unittest.TestCase):
    def test_newest_observation(self):
        old = {'branch': (1, True), 'drive': (0, True)}
        now = {'branch': (3, False)}
        held = r.receive(old, now, 3)
        self.assertEqual(held, {'branch': (3, False), 'drive': (0, True)})
        self.assertEqual(r.receive(held, old, 4), held)
        self.assertEqual(r.receive(held, now, 4), held)
        self.assertEqual(r.receive(now, old, 4), held)
        self.assertEqual(old['branch'], (1, True))

    def test_rejections(self):
        held = {'drive': (3, False)}
        with self.assertRaisesRegex(ValueError, 'conflicting observations'):
            r.receive(held, {'side': (1, True), 'drive': (3, True)}, 4)
        self.assertEqual(held, {'drive': (3, False)})
        for value in [(5, True), (-1, True), (True, True), (1, 1)]:
            with self.assertRaisesRegex(ValueError, 'invalid dated observation'):
                r.receive(held, {'side': value}, 4)
        with self.assertRaisesRegex(ValueError, 'invalid delivery day'):
            r.receive(held, {}, -1)


class Reports(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env19/results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.cases = cls.data['cases']
        cls.source = r.v.b.load(BUILD, 'env18', r.ENV18)['cases']
        cls.controls = r.v.b.load(BUILD, 'env1a', r.v.e.ENV1A)['evidence']

    def histories(self):
        for source, case in zip(self.source, self.cases, strict=True):
            land = self.controls[source['seed']][source['arm']]['surface']
            ground = {e['id']: e for e in land['edges']}
            mine = {e['id']: e for e in source['mine']['edges']}
            yield source, case, ground | mine, set(ground), set(mine)

    def test_accounts_and_control(self):
        self.assertEqual(len(self.cases), 182)
        for source, case, edges, roads, mine in self.histories():
            for key in ('site', 'seed', 'arm'):
                self.assertEqual(case[key], source[key])
            self.assertCountEqual([row['edge'] for row in case['closures']], mine)
            for mode in ('blank', 'survey'):
                account = case['reports'][mode]
                visit = source['runs']['360'][mode][0]
                walked = set(visit['steps'])
                prior = set(source['chart']) if mode == 'survey' else set()
                expected = {k: [int(k in walked), True] for k in prior | walked}
                self.assertEqual(account['observed'], expected)
                for i, (name, (start, end)) in enumerate(r.TRIPS.items()):
                    plan = account['plans'][name]
                    self.assertEqual(plan['seconds'], visit['walk'][i])
                    self.assertEqual(case['possible'][name], source['possible'][i])
                    self.assert_plan(plan, edges, roads | prior | walked, start, end)
                    self.assertEqual(account['seen'][name],
                                     {k: [3, True] for k in plan['legs'] if k in mine})

    def assert_plan(self, plan, edges, allowed, start, end):
        best = routes(edges, allowed, start).get(end)
        self.assertEqual(plan['seconds'], best)
        self.assertLessEqual(set(plan['legs']), allowed)
        if best is None:
            self.assertFalse(plan['legs'])
        else:
            self.assertEqual(replay(edges, start, plan['legs']), (end, best))

    def test_closures(self):
        for _, case, edges, roads, mine in self.histories():
            for trial in case['closures']:
                blocked = trial['edge']
                expected = set()
                for name, (start, end) in r.TRIPS.items():
                    open_steps = (roads | mine) - {blocked}
                    best = routes(edges, open_steps, start).get(end)
                    self.assertEqual(trial['possible'][name], best)
                    for mode, account in case['reports'].items():
                        plan = account['plans'][name]
                        held = roads | set(account['observed'])
                        if blocked not in plan['legs']:
                            # No notice from other people, even on a charted side passage.
                            self.assert_plan(plan, edges, held - {blocked}, start, end)
                            continue
                        actor = mode + '-' + name
                        expected.add(actor)
                        hit = trial['hits'][actor]
                        self.check_trip(hit, edges, held, mine, plan, blocked, start, end)
                self.assertEqual(set(trial['hits']), expected)

    def check_trip(self, hit, edges, held, mine, plan, blocked, start, end):
        prefix = plan['legs'][:plan['legs'].index(blocked)]
        self.assertEqual(prefix, hit['prefix'])
        at, elapsed = replay(edges, start, prefix)
        self.assertEqual((at, elapsed), (hit['at'], hit['elapsed']))
        self.assertIn(at, [edges[blocked]['a'], edges[blocked]['b']])
        allowed = held - {blocked}
        best = routes(edges, allowed, at)
        self.assertEqual(hit['failed'], end not in best)
        target = end if end in best else start
        actual = prefix + hit['rest']
        self.assertLessEqual(set(actual), allowed)
        self.assertEqual(replay(edges, start, actual), (target, hit['total']))
        self.assertEqual(hit['total'], elapsed + best[target])
        seen = {k: [3, True] for k in actual if k in mine}
        seen[blocked] = [3, False]
        self.assertEqual(hit['seen'], seen)
        self.assert_plan(hit['next_plan'], edges, allowed, start, end)

    def test_loop(self):
        case = next(c for c in self.cases if c['arm'] == 'aligned' and c['seed'] == 21)
        row = next(t for t in case['closures'] if t['edge'] == 'b_step_9')
        blank, survey = (row['hits'][m+'-out'] for m in r.MODES)
        self.assertEqual(blank['prefix'], survey['prefix'])
        self.assertEqual(survey['elapsed'], 166)
        self.assertEqual((blank['total'], survey['total']), (876, 427))
        self.assertEqual(blank['next_plan']['legs'], ['s_road'])
        self.assertEqual(row['possible']['out'], 427)
        self.assertEqual(blank['next_plan']['seconds'], 551)
        self.assertEqual(survey['next_plan']['seconds'], 427)
        detour = set(survey['rest']) - set(case['reports']['blank']['observed']) - {'s_east'}
        self.assertEqual(detour, {f'b_step_{i}' for i in (7, 8, 10, 12)})
        source = next(s for s in self.source if s['arm'] == 'aligned' and s['seed'] == 21)
        self.assertTrue(detour.isdisjoint(source['chart']))
        self.assertLessEqual(detour, set(source['runs']['360']['survey'][0]['steps']))

    def test_late_copy_after_reload(self):
        case = next(c for c in self.cases if c['arm'] == 'shifted' and c['seed'] == 29)
        report = case['reports']['survey']
        for trial in case['closures']:
            key = trial['edge']
            if key not in report['observed']:
                continue
            hit = trial['hits'].get('survey-out')
            seen = hit['seen'] if hit else report['seen']['out']
            at_end = r.receive(report['observed'], seen, 3)
            saved = json.loads(json.dumps(at_end))
            again = r.receive(saved, report['observed'], 4)
            self.assertEqual(again, saved)
            # A traveler who never tried the closed leg still believes it open.
            self.assertEqual(again[key], [3, False] if hit else report['observed'][key])

    def test_retreat(self):
        case = next(c for c in self.cases if c['arm'] == 'aligned' and c['seed'] == 65)
        row = next(t for t in case['closures'] if t['edge'] == 'b_step_21')
        hit = row['hits']['survey-out']
        self.assertTrue(hit['failed'])
        self.assertIsNone(row['possible']['out'])
        self.assertIsNone(hit['next_plan']['seconds'])
        self.assertEqual((hit['elapsed'], hit['total']), (1239, 2501))

    def test_counts(self):
        for mode, values in [('blank', (39, 625, 64, 0, 38, 2, 5)),
                             ('survey', (46, 745, 81, 8, 0, 0, 0))]:
            for direction in r.TRIPS:
                counts = self.data['totals'][mode][direction]
                self.assertEqual(counts['closures'], 3915)
                self.assertEqual(tuple(counts[k] for k in (
                    'uses_mine', 'stopped', 'retreat', 'detour', 'gap', 'gap_after_stop',
                    'unknown_trip')), values)

    def test_fixed_seed_and_replay(self):
        self.assertEqual(sha256(self.raw).hexdigest(), DIGEST)
        source = next(s for s in self.source if s['arm'] == 'aligned' and s['seed'] == 21)
        control = self.controls[21]['aligned']['surface']
        before = r.inputs.canonical([source, control])
        again = r.compare(source, control, BUILD)
        self.assertEqual(before, r.inputs.canonical([source, control]))
        self.assertIn(json.loads(r.inputs.canonical(again)), self.cases)
        self.assertEqual((r.inputs.canonical(r.experiment(BUILD))+'\n').encode(), self.raw)


if __name__ == '__main__':
    unittest.main()
