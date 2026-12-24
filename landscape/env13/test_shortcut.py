"""Check ENV13 against a full directed street graph and fresh C1 runs."""
from collections import Counter
from hashlib import sha256
from heapq import heappop, heappush
import json
from pathlib import Path
import sys
import unittest

import shortcut as x

BUILD = x.inputs.BUILD


def distances(v, start, link, extra):
    graph = [[] for _ in range(x.village.SIZE)]
    for (u, w), (cost, _) in v.roads.items():
        graph[u].append((w, cost))
        graph[w].append((u, cost))
    graph[x.WEST].append((x.EAST, link[0]+2*extra))
    graph[x.EAST].append((x.WEST, link[1]+2*extra))
    best = {}
    queue = [(0, start)]
    while queue:
        cost, u = heappop(queue)
        if u in best:
            continue
        best[u] = cost
        for w, length in graph[u]:
            if w not in best:
                heappush(queue, (cost+length, w))
    return best


class Shortcut(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env13' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.staff = x.s.load(BUILD, 'env12', x.ENV12)
        cls.links = {h['seed']: h for h in cls.data['links']}

    def test_directions_and_ties(self):
        # Direct street costs 100 s each way. A trip with a tied return
        # takes the link once. The reverse approach must swap its costs.
        self.assertEqual(x.trip((100, 10, 300), (89, 90), 0), (199, 1))
        self.assertEqual(x.trip((100, 300, 10), (89, 90), 0), (199, 1))
        self.assertEqual(x.trip((100, 10, 300), (89, 90), 1), (200, 0))
        self.assertEqual(x.trip((100, 10, 300), (90, 90), 0), (200, 0))

    def test_directed_graph_and_menus(self):
        for bridge in (False, True):
            v = x.village.Village(42, bridge, BUILD)
            access = x.Access(v)
            for key in ('road', 'gallery'):
                for extra in x.APPROACHES:
                    link = self.links[77][key]
                    trips, menu = access.menu(link, extra)
                    costs = {a: distances(v, a, link, extra) for a in v.homes + v.work}
                    self.assertEqual(menu[1::3], v.t.visits[1::3])
                    self.assertEqual(menu[2::3], v.t.visits[2::3])
                    for i, job in enumerate(v.job):
                        home = v.homes[i//4]
                        for j, dest in enumerate([job] + [v.work[k] for k in v.venue[i]]):
                            a, b = costs[home][dest], costs[dest][home]
                            old = v.walk.cost(home, dest)
                            self.assertEqual(trips[6*i+j], (a+b, int(a<old) + int(b<old)))
                            if j:
                                self.assertEqual(menu[3*(5*i+j-1)], (a+b)*10000//240)

    def test_matched_openings(self):
        self.assertEqual(len(self.data['excluded']), 18)
        self.assertEqual(self.data['excluded'], self.staff['excluded'])
        for name, sample in self.data['samples'].items():
            for layout, group in sample.items():
                rows = [r for r in self.staff['samples'][name]['rows'] if r['layout'] == layout]
                for row, w in zip(rows, group['windows'], strict=True):
                    self.assertEqual((row['seed'], row['first']), (w['seed'], w['first']))
                    expected = list(x.opened(self.staff['sites'], row))
                    for k in ('0', '30'):
                        self.assertEqual([(r['hill'], r['opened'], r['needs_order']) for r in w[k]], expected)

    def test_closed_or_unreported(self):
        survey = x.s.load(BUILD, 'env3', x.s.ENV3)
        for hill in self.links.values():
            row = next(r for r in survey['rows'] if r['seed'] == hill['seed'])
            self.assertEqual(hill['road'], row['blocked_s'])
            self.assertEqual(hill['gallery'], row['gallery_s'])
            self.assertTrue(all(a < b for a, b in zip(hill['gallery'], hill['road'])))
        # The no-report control gets only the known road even after clearance.
        self.assertEqual(x.evidence(survey['rows'][12], BUILD), self.links[12])

    def test_competing_crossings(self):
        fastest = min(min(h['gallery']) for h in self.links.values())
        for seed in (0, 42, 104):
            for bridge, cost in [(False, 435), (True, 210)]:
                v = x.village.Village(seed, bridge, BUILD)
                self.assertEqual(v.walk.cost(x.WEST, x.EAST), cost)
        self.assertGreater(fastest, 210)
        self.assertGreater(min(self.links[90]['gallery']), 435)
        for sample in self.data['samples'].values():
            for t in sample['bridge']['totals'].values():
                for key in ('used', 'users', 'legs', 'actual_saved_s', 'fixed_saved_s',
                            'added', 'switched', 'dropped'):
                    self.assertEqual(t[key], 0)
            for w in sample['original']['windows']:
                self.assertTrue(all(not r['used'] for r in w['0'] if r['hill'] == 90))

    def test_fresh_day_25(self):
        # Replay from day 1 without history() or follow_up(). Commitments through
        # day 24 are identical even when the branch ends on a payday.
        row = next(r for r in self.staff['samples']['additional']['rows']
                   if (r['seed'], r['layout'], r['first']) == (104, 'original', 13))
        choices = []
        for key in ('road', 'gallery'):
            v = x.village.Village(104, False, BUILD, days=25)
            t = v.t
            for _ in range(12):
                t.step()
            for worker in row['relief']['shifts']:
                if worker is not None:
                    x.s.miss_shift(t, worker)
                t.step()
            present = [not (a & 255) for a in t.accounts[3::4]]
            graph = {a: distances(v, a, self.links[12][key], 0) for a in v.homes + v.work}
            for i in range(t.p.n):
                h = v.homes[i//4]
                for j, venue in enumerate(v.venue[i]):
                    dest = v.work[venue]
                    t.visits[3*(5*i+j)] = (graph[h][dest] + graph[dest][h])*10000//240
            t.step()
            t.validate()
            choices.append((present, list(t.actions), graph))
        (work, before, old), (same, after, new) = choices
        self.assertEqual(work, same)
        self.assertEqual([(i, a, b) for i, (a, b) in enumerate(zip(before, after)) if a != b],
                         [(147, 5, 3), (335, 5, 3)])

        def walking(graph, actions):
            seconds = 0
            for i, action in enumerate(actions):
                h = v.homes[i//4]
                if work[i]:
                    dest = v.job[i]
                    seconds += graph[h][dest] + graph[dest][h]
                if action:
                    dest = v.work[v.venue[i][action-1]]
                    seconds += graph[h][dest] + graph[dest][h]
            return seconds

        windows = self.data['samples']['additional']['original']['windows']
        saved = next(r for w in windows if w['seed'] == 104 and w['first'] == 13
                     for r in w['0'] if r['hill'] == 12)
        initial = walking(old, before)
        self.assertEqual(initial - walking(new, before), saved['fixed_saved_s'])
        self.assertEqual(initial - walking(new, after), saved['actual_saved_s'])
        self.assertEqual((saved['fixed_saved_s'], saved['actual_saved_s']), (456, -888))

    def test_flow_and_standing_control(self):
        total = Counter()
        for name, sample in self.data['samples'].items():
            for layout, group in sample.items():
                rows = [r for r in self.staff['samples'][name]['rows'] if r['layout'] == layout]
                for row, window in zip(rows, group['windows'], strict=True):
                    available = [12-j for j, i in enumerate(row['relief']['shifts']) if i is not None]
                    for k in ('0', '30'):
                        for r in window[k]:
                            h = self.links[r['hill']]
                            saving = sum(h['road']) - sum(h['gallery'])
                            self.assertEqual(r['needs_order'], max(available)*saving <= 3600)
                            trips = r['commutes'] + r['visits']
                            self.assertEqual(r['legs'], 2*trips - r['single'])
                            self.assertLessEqual(max(r['visits'], r['commutes']), r['users'])
                            self.assertLessEqual(r['users'], trips)
                            self.assertLessEqual(r['porter_users'], min(2, r['users']))
                            self.assertGreaterEqual(r['fixed_saved_s'], 0)
                            self.assertEqual(r['used'], int(bool(r['users'])))
                            if not (r['added'] or r['dropped'] or r['switched']):
                                self.assertEqual(r['fixed_saved_s'], r['actual_saved_s'])
                total.update(group['totals']['0'])
        self.assertEqual((total['comparisons'], total['open']), (57400, 13302))
        self.assertEqual((total['used'], total['users'], total['more_walking']), (5951, 68925, 32))

    def test_one_person_two_trips(self):
        old = [(400, 0)]*6
        new = [(300, 2), (360, 1)] + old[2:]
        item = x.measure([True], [1], [1], old, new, {0})
        self.assertEqual((item['users'], item['porter_users'], item['legs']), (1, 1, 3))
        self.assertEqual((item['single'], item['actual_saved_s']), (1, 140))
        away = x.measure([False], [0], [1], old, new, set())
        self.assertEqual((away['commutes'], away['visits'], away['added']), (0, 1, 1))
        self.assertEqual((away['fixed_saved_s'], away['actual_saved_s']), (0, -360))

    def test_wide_replay(self):
        wide = x.inputs.canonical(x.experiment(BUILD, wide=1)) + '\n'
        self.assertEqual(sha256(wide.encode()).digest(), sha256(self.raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
