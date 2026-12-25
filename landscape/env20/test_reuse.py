"""Independent routes, reference traces and exact ENV20 replay."""
from collections import defaultdict
from hashlib import sha256
import unittest

import reuse as u
import history as h

BUILD = u.inputs.BUILD
PIN = '5564d1283d2c43d811a3b3e86e37d4aff5ef7a578bfcc65efea5e8fbf15006b6'


def reference(part, known, budget):
    """Enumerate simple paths in the report, then walk the actual mine separately."""
    positions = part['nodes']
    legs = defaultdict(list)
    heard = defaultdict(list)
    for i, e in enumerate(part['edges']):
        for p, q, t in [(e['a'], e['b'], 0), (e['b'], e['a'], 1)]:
            legs[p].append((q, i, *e['seconds']['foot']))
            if e['id'] in known:
                heard[p].append((q, e['seconds']['foot'][t], sum(e['seconds']['foot'])))
    shortest = {}

    def explore(path, seconds, total):
        p = path[-1]
        if len(heard[p]) == 1 and p not in ('west', 'east'):
            row = (seconds, [positions[n] for n in path], total, path)
            shortest[p] = min(shortest.get(p, row), row)
        for q, dt, cost in heard[p]:
            if q not in path:
                explore(path+[q], seconds+dt, total+cost)

    explore(['west'], 0, 0)
    choices = [(cost, pts, path[1:]) for _, pts, cost, path in shortest.values()
               if cost <= budget and 'east' not in path]
    return legs, min(choices)[2] if choices else []


def station(name):
    return {'west': 0, 'east': 1}[name] if name in ('west', 'east') else int(name[10:])


def walk(legs, coords, route, closed, budget):
    p, trace, time = 'west', ['west'], 0
    while True:
        if p == 'east':
            reason = u.EXIT
            break
        if p != 'west' and len(legs[p]) == 1:
            reason = u.FACE
            break
        options = []
        x, y, _ = coords[p]
        for q, index, f, b in legs[p]:
            if q in trace:
                continue
            a, z, _ = coords[q]
            rank = 0 if a > x else 1 if z > y else 2 if a < x else 3
            if len(trace) <= len(route):
                rank = -1 if q == route[len(trace)-1] else rank
            options.append((rank, q, index, f+b))
        if not options:
            reason = u.EXHAUSTED
            break
        _, q, index, cost = min(options)
        if index == closed:
            reason = u.BLOCK
            break
        if time + cost > budget:
            reason = u.TIME
            break
        trace.append(q)
        p, time = q, time+cost
    return reason, time, [station(n) for n in trace[1:]]


def open_history(data):
    return h.History(data, sha256(data).digest(), h.PINS)


class Reuse(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fn = u.load(BUILD)
        cls.rows, cls.totals = u.experiment(BUILD)

    def test_every_carry(self):
        for i, (site, record) in enumerate(u.sites(BUILD)):
            part = site['mine']
            before = u.inputs.canonical(part)
            graph, ids = u.graph(part)
            known = record['reports']['survey']['observed']
            for budget in u.BUDGETS:
                legs, route = reference(part, known, budget)
                guide = u.guide(part, ids, known, budget)
                self.assertEqual(tuple(map(station, route)), guide)
                for j in range(len(part['edges'])+1):
                    for mode in range(2):
                        args = guide if mode else ()
                        trip = u.carry(self.fn, graph, args, j-1 if j else u.N, budget)
                        expected = walk(legs, part['nodes'], route if mode else [], j-1, budget)
                        self.assertEqual((trip.reason, trip.seconds, trip.path[:trip.count]), expected)
                        if budget == 240:
                            face = expected[2][-1] if expected[0] == u.FACE else 0
                            self.assertEqual(self.rows[i][j][mode], face)
            self.assertEqual(before, u.inputs.canonical(part))

    def test_boundary_and_false_tip(self):
        mine = u.Mine()
        mine[0][0][:] = 2, 10, 0
        mine[2][2][:] = 0, 16, 0
        self.assertEqual(u.carry(self.fn, mine, [2], u.N, 25).reason, u.TIME)
        self.assertEqual(u.carry(self.fn, mine, [2], u.N, 26).face, 2)
        # A blocked continuation cannot become a mounting wall.
        mine[2][1][:] = 3, 5, 1
        mine[3][3][:] = 2, 5, 1
        trip = u.carry(self.fn, mine, [2], 1, 36)
        self.assertEqual((trip.reason, trip.face, trip.seconds), (u.BLOCK, 0, 26))
        self.assertEqual(u.carry(self.fn, mine, [2], u.N, 36).face, 3)
        for invalid in ([-1], [256], [u.N]):
            with self.assertRaisesRegex(ValueError, 'invalid carry'):
                u.carry(self.fn, mine, invalid, u.N, 36)

    def test_histories(self):
        for wide in (True, False):
            install = h.encode(self.rows, False, wide)
            removal = h.encode(self.rows, True, wide)
            self.assertEqual(install+b'\x06', removal)
            self.assertEqual(removal, h.encode(self.rows, True, wide))
            held, gone = open_history(install), open_history(removal)
            for site, group in enumerate(self.rows):
                for closure, pair in enumerate(group):
                    for mode, face in enumerate(pair):
                        self.assertEqual(held.face(site, mode, closure), face)
                        self.assertEqual(gone.face(site, mode, closure), face)
                        for day in (4, 5, 6, 7):
                            expected = h.UNKNOWN if not pair[0] else h.BARE
                            if face and face == pair[0] and day >= 5:
                                expected = h.RACK
                            args = site, mode, closure, day
                            self.assertEqual(held.revisit(*args), bytes([expected]))
                            if expected == h.RACK and day >= 6:
                                expected = h.SOCKETS
                            self.assertEqual(gone.revisit(*args), bytes([expected]))

    def test_hill_zero(self):
        site, record = next(u.sites(BUILD))
        self.assertEqual((site['seed'], site['arm']), (0, 'aligned'))
        part = site['mine']
        graph, ids = u.graph(part)
        path = u.guide(part, ids, record['reports']['survey']['observed'], 240)
        self.assertEqual(part['nodes']['b_station_10'], [960, 1225, 3494])
        a, b = [u.carry(self.fn, graph, route, u.N, 240) for route in ((), path)]
        self.assertEqual((a.face, a.seconds, b.face, b.seconds), (12, 212, 10, 182))
        self.assertEqual(u.carry(self.fn, graph, path, 8, 240).reason, u.BLOCK)
        self.assertEqual(u.carry(self.fn, graph, (), 8, 240).face, 12)

    def test_hidden_trace(self):
        # Aligned 0. The same walk inspects a different wall from the guided group.
        held, gone = [open_history(h.encode(self.rows, order)) for order in (False, True)]
        self.assertEqual(self.rows[0][0], (12, 10))
        self.assertEqual(held.revisit(0, 1, 0, 7), gone.revisit(0, 1, 0, 7))
        self.assertEqual(gone.revisit(0, 1, 0, 7), bytes([h.BARE]))
        self.assertEqual(held.revisit(0, 0, 0, 7), bytes([h.RACK]))
        self.assertEqual(gone.revisit(0, 0, 0, 7), bytes([h.SOCKETS]))
        self.assertEqual(self.rows[0][9], (12, 0))
        self.assertEqual(gone.revisit(0, 1, 9, 7), bytes([h.BARE]))

    def test_invalid_and_rollback(self):
        good = h.encode(self.rows, True)
        for bad in (good[:-2], good+b'\x06', good[:3]+b'\0'+good[4:]):
            with self.assertRaisesRegex(ValueError, 'unresolved'):
                open_history(bad)
        for digest, pins in [(bytes(32), h.PINS), (bytes.fromhex(PIN), None)]:
            with self.assertRaisesRegex(ValueError, 'unresolved'):
                h.History(good, digest, pins)
        saved = open_history(good)
        for index in [(-1, 1, 1), (182, 0, 0), (0, 2, 1), (0, 1, 23)]:
            with self.assertRaises(ValueError):
                saved.face(*index)
        change = [list(group) for group in self.rows]
        change[-1][-1] = (2 if change[-1][0][0] != 2 else 3, 0)
        with self.assertRaisesRegex(ValueError, 'closure moved'):
            h.encode(change, True)
        self.assertEqual(saved.data, h.encode(self.rows, True))

    def test_controls(self):
        for key, expected in [((240, False), (137, 181, 87, 50)),
                              ((240, True), (1695, 2532, 919, 689)),
                              ((180, False), (25, 102, 0, 25)),
                              ((360, False), (137, 181, 87, 50))]:
            stats = self.totals[key]
            self.assertEqual(tuple(stats[k] for k in ('blank', 'report', 'moved', 'found')), expected)
        self.assertEqual(self.totals[240, True]['loss'], 87)

    def test_replay(self):
        data = (BUILD / 'env20/results.bin').read_bytes()
        self.assertEqual(sha256(data).hexdigest(), PIN)
        self.assertEqual(data, h.encode(self.rows, True))


if __name__ == '__main__':
    unittest.main()
