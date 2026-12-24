"""ENV1 A. Exercise the native survey with the frozen inputs and isolated controls."""
from collections import Counter
from heapq import heappop, heappush
import json
import unittest

import inputs
import surface


def control():
    grid = dict(cols=9, rows=7, step_m=10, bed_cm=[0]*63, water=[0]*63, travel=[0]*63)
    nodes = dict(yard=[10, 30, 0], west=[30, 30, 0], east=[50, 30, 0], pit=[70, 30, 0])
    return dict(id='control', nodes=nodes, terrain=grid, rejection=None)


def by_id(part):
    return {e['id']: e for e in part['edges']}


def duration(grid, i, j, cart):
    """Independent step calculation in hundredths of a second."""
    w = grid['cols']
    run = 1000 if abs(j-i) in (1, w) else 1414
    dz = grid['bed_cm'][j] - grid['bed_cm'][i]
    if abs(dz)*100 > run*(12 if cart else 35):
        return None
    resistance = grid['travel'][i] + grid['travel'][j]
    base = run * (100 if cart else 80) * (200 + resistance)
    return (base + 19999)//20000 + (max(0, dz)*(10 if cart else 6)
                                     + max(0, -dz)*(4 if cart else 2))


def permitted(site, edge):
    g = site['terrain']
    w = g['cols']
    cells = {i for i, wet in enumerate(g['water']) if not wet}
    for name, (x, y, _) in site['nodes'].items():
        if name not in (edge['a'], edge['b']):
            cells.discard(y//10*w + x//10)
    if edge['id'] == 's_road':
        left, _, z1 = site['nodes']['west']
        right, _, z2 = site['nodes']['east']
        cells = {i for i in cells if not (left <= i%w*10 <= right and
                                           g['bed_cm'][i] > max(z1, z2))}
    return cells


def best_cart_trip(grid, cells, start, end):
    """Check minimum round-trip cost using a separate Python priority queue."""
    w = grid['cols']
    queue, visited = [(0, start)], set()
    while queue:
        cost, i = heappop(queue)
        if i == end:
            return cost
        if i in visited:
            continue
        visited.add(i)
        for offset in (-w, 0, w):
            for dx in (-1, 0, 1):
                j = i + offset + dx
                if j in visited or j not in cells or abs(j%w - i%w) > 1:
                    continue
                if i + offset not in cells or i + dx not in cells:
                    continue
                out = duration(grid, i, j, True)
                if out is not None:
                    heappush(queue, (cost + out + duration(grid, j, i, True), j))
    return None


def dry_connected(site, key, a, b):
    # With wet-corner cutting forbidden, any legal diagonal can be
    # replaced by two dry axial steps when ignoring grade.
    w = site['terrain']['cols']
    cells = permitted(site, dict(a=a, b=b, id=key))
    def index(name):
        x, y, _ = site['nodes'][name]
        return y//10*w + x//10
    pending = [index(a)]
    end = index(b)
    while pending:
        i = pending.pop()
        if i not in cells:
            continue
        if i == end:
            return True
        cells.remove(i)
        pending.extend((i-w, i+w))
        if i%w:
            pending.append(i-1)
        if i%w < w-1:
            pending.append(i+1)
    return False


class Surface(unittest.TestCase):
    def check_part(self, site, part, optimal=False):
        inputs.validate_part(site, part, 'surface')
        self.assertEqual(part['nodes'], site['nodes'])
        self.assertEqual(part, json.loads(inputs.canonical(part)))
        g = site['terrain']
        w = g['cols']
        edges = by_id(part)
        for key, a, b in [('s_road','yard','pit'), ('s_west','yard','west'), ('s_east','east','pit')]:
            if key not in edges:
                self.assertTrue(any(msg.startswith(key + ':') for msg in part['reasons']))
                self.assertEqual(dry_connected(site, key, a, b),
                                 f'{key}: all dry paths exceed 35% grade' in part['reasons'])
                continue
            edge = edges[key]
            self.assertEqual((edge['a'], edge['b']), (a, b))
            allowed = permitted(site, edge)
            path = []
            for x, y, z in edge['path']:
                i = y//10*w + x//10
                self.assertEqual((x, y, z), (i%w*10, i//w*10, g['bed_cm'][i]))
                self.assertIn(i, allowed)
                path.append(i)
            self.assertEqual(len(path), len(set(path)))
            for i, j in zip(path, path[1:]):
                self.assertEqual(max(abs(i%w-j%w), abs(i//w-j//w)), 1)
                self.assertIn(i//w*w + j%w, allowed)
                self.assertIn(j//w*w + i%w, allowed)
            for mode in ('foot', 'cart'):
                if edge['width_cm'] < inputs.MIN_WIDTH_CM[mode]:
                    self.assertEqual(edge['seconds'][mode], [None, None])
                    self.assertTrue(any(key in msg and mode in msg for msg in part['reasons']))
                    continue
                trip = 0
                for k, steps in enumerate((path, path[::-1])):
                    cost = sum(duration(g, i, j, mode == 'cart') for i, j in zip(steps, steps[1:]))
                    self.assertEqual(edge['seconds'][mode][k], (cost + 99)//100)
                    trip += cost
                if optimal and mode == 'cart':
                    self.assertEqual(trip, best_cart_trip(g, allowed, path[0], path[-1]))

    def test_pinned_replay_and_optimality(self):
        site = inputs.make_site()
        before = inputs.canonical(site)
        first = surface.generate(site)
        self.assertEqual(inputs.canonical(site), before)
        self.assertEqual(first, surface.generate(json.loads(before), inputs.BUILD))
        self.assertEqual(list(by_id(first)), ['s_road', 's_west', 's_east'])
        self.assertEqual(first['reasons'], [])
        self.check_part(site, first, optimal=True)
        print('Seed 42 seconds', {e['id']: e['seconds'] for e in first['edges']})

    def test_hand_timing_and_resistance(self):
        site = control()
        g = site['terrain']
        # Two 10 m steps uphill by 50 cm each. Force a unique straight path.
        g['water'] = [int(i//9 != 3) for i in range(63)]
        g['bed_cm'][29:31] = [50, 100]
        site['nodes']['west'][2] = 100
        self.assertEqual(by_id(surface.generate(site))['s_west']['seconds'],
                         dict(foot=[22,18], cart=[30,24]))
        g['travel'][29] = 100
        self.assertEqual(by_id(surface.generate(site))['s_west']['seconds'],
                         dict(foot=[30,26], cart=[40,34]))

    def test_grade_boundaries_and_omissions(self):
        site = control()
        g = site['terrain']
        g['water'] = [int(i//9 != 3) for i in range(63)]
        for rise in (120, 121, 350, 351):
            g['bed_cm'][29] = rise
            part = surface.generate(site)
            self.check_part(site, part)
            edges = by_id(part)
            self.assertIn('s_east', edges)
            if rise == 351:
                self.assertNotIn('s_west', edges)
                self.assertIn('s_west: all dry paths exceed 35% grade', part['reasons'])
            elif rise > 120:
                self.assertEqual(edges['s_west']['width_cm'], 100)
                self.assertEqual(edges['s_west']['seconds']['cart'], [None, None])
            else:
                self.assertEqual(edges['s_west']['seconds']['cart'], [37, 37])

    def test_wet_corners_and_isolated_approach(self):
        site = control()
        for i in (21, 29, 31, 39):
            site['terrain']['water'][i] = 2
        part = surface.generate(site)
        self.check_part(site, part)
        self.assertEqual(list(by_id(part)), ['s_road', 's_east'])
        self.assertEqual(part['reasons'], ['s_west: no dry path in the permitted corridor'])
        site['terrain']['water'][28] = 1
        self.assertEqual(list(by_id(surface.generate(site))), ['s_east'])

    def test_skirt_ridge_and_avoid_resistance(self):
        site = control()
        # A low but raised cross section extends north of the mouths.
        for i in (13, 22, 31):
            site['terrain']['bed_cm'][i] = 10
        part = surface.generate(site)
        self.check_part(site, part, optimal=True)
        self.assertIn([40, 40, 0], by_id(part)['s_road']['path'])
        # Open an equally low route to the north. Row-major ties favor it.
        site['terrain']['bed_cm'][22] = 0
        part = surface.generate(site)
        self.check_part(site, part, optimal=True)
        self.assertIn([40, 20, 0], by_id(part)['s_road']['path'])
        # Increase only resistance on the northern path.
        site['terrain']['travel'][19:25] = [100]*6
        part = surface.generate(site)
        self.check_part(site, part, optimal=True)
        self.assertIn([40, 40, 0], by_id(part)['s_road']['path'])

    def test_bad_anchor_and_grid(self):
        for k in (0, 1, 2):
            site = control()
            site['nodes']['east'][k] += 1
            with self.assertRaises(ValueError):
                surface.generate(site)
        site = control()
        site['terrain']['bed_cm'].pop()
        with self.assertRaises(ValueError):
            surface.generate(site)

    def test_frozen_sample(self):
        rejected, failures, counts = [], {}, Counter()
        for seed in inputs.SEEDS:
            site = inputs.make_site(seed)
            if site['rejection'] is not None:
                with self.assertRaisesRegex(ValueError, site['rejection']):
                    surface.generate(site)
                rejected.append(seed)
                continue
            part = surface.generate(site)
            self.check_part(site, part)
            if part['reasons']:
                failures[seed] = part['reasons']
            for edge in part['edges']:
                for mode, pair in edge['seconds'].items():
                    if all(pair):
                        counts[edge['id'], mode] += 1
        self.assertEqual(rejected, [9, 44, 57, 58])
        print('Terrain rejections', rejected)
        print('Surface exceptions by seed', failures)
        print('Two-way links by mode', sorted(counts.items()))


if __name__ == '__main__':
    unittest.main()
