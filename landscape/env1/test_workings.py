"""B-only checks. The synthetic trenches below are outside the 100-site sample."""
from collections import Counter
from copy import deepcopy
import json
import math
import unittest

import inputs
import workings


def ridge(profile=None, richness=60):
    """One row of diggable ground. Both crews face the same material."""
    if profile is None:
        profile = [0] + [500]*15 + [0]
    n = len(profile)
    grid = dict(cols=n, rows=5, step_m=10)
    bed = [-500]*(5*n)
    bed[2*n:3*n] = profile
    return dict(id='synthetic', rejection=None, limits=dict(inputs.LIMITS),
                terrain=dict(grid, bed_cm=bed),
                nodes=dict(west=[0, 20, profile[0]], east=[10*(n-1), 20, profile[-1]]),
                clay=dict(grid, bottom_cm=-150, top_cm=150, richness=[richness]*(5*n)))


def linked(part):
    seen = {'west'}
    for _ in part['edges']:
        for e in part['edges']:
            if e['a'] in seen or e['b'] in seen:
                seen.update((e['a'], e['b']))
    return 'east' in seen


def segments(path):
    return [tuple(sorted((tuple(a), tuple(b)))) for a, b in zip(path, path[1:])]


class Workings(unittest.TestCase):
    def audit(self, site, histories):
        inputs.validate_histories(site, histories)
        work = histories['working']
        old = histories['abandoned']
        self.assertEqual(work, {**old, 'kind': 'working', 'block': None,
                                'reasons': work['reasons']})
        self.assertEqual(histories['untouched']['edges'], [])
        self.assertEqual(set(histories['untouched']['nodes']), {'west', 'east'})
        self.assertEqual(len(work['nodes']), len(set(map(tuple, work['nodes'].values()))))
        grid = site['terrain']
        dug, emitted = [], []
        points = []
        for name, crew in work['crews'].items():
            path = crew['path']
            self.assertEqual(path[0], site['nodes'][name])
            self.assertEqual(len(path)-1, len(crew['scores']))
            self.assertEqual(len(path)-1, len(crew['yield_index']))
            self.assertTrue(all(s > 0 for s in crew['scores']))
            self.assertEqual(len(path), len(crew['roof_cm']))
            points.append(set(map(tuple, path)))
            self.assertEqual(len(points[-1]), len(path))
            dug.extend(segments(path))
            length = 0
            for i, (x, y, z) in enumerate(path[1:], 1):
                a, b, h = path[i-1]
                self.assertEqual(sorted([abs(x-a), abs(y-b)]), [0, 10])
                self.assertLessEqual(abs(h-z), 60)
                length += math.ceil(math.hypot(1000, h-z))
                bed = grid['bed_cm'][y//10 * grid['cols'] + x//10]
                self.assertLess(z, bed)
                self.assertEqual(crew['roof_cm'][i], bed-z-200)
                if i >= 3 or crew['roof_cm'][i-1] >= 50:
                    self.assertGreaterEqual(bed-z-200, 50)
            self.assertEqual(length, crew['length_cm'])
            self.assertLessEqual(length, 100*site['limits']['max_dig_m_per_crew'])
        contacts = points[0] & points[1]
        self.assertEqual(linked(work), bool(contacts))
        self.assertTrue(contacts <= set(map(tuple, work['nodes'].values())))
        for e in work['edges']:
            emitted.extend(segments(e['path']))
            self.assertEqual((e['width_cm'], e['height_cm']), (130, 200))
            self.assertEqual(e['seconds']['cart'], [None, None])
            self.assertTrue(all(e['seconds']['foot']))
            self.assertFalse(contacts & set(map(tuple, e['path'][1:-1])))
        self.assertCountEqual(dug, emitted)
        self.assertEqual(len(dug), len(set(dug)))
        if old['block']:
            block = old['block']
            edge = next(e for e in work['edges'] if e['id'] == block['edge'])
            i = block['index']
            self.assertTrue(0 < i < len(edge['path'])-1)
            x, y, z = edge['path'][i]
            self.assertGreaterEqual(grid['bed_cm'][y//10 * grid['cols'] + x//10]-z, 250)
        else:
            self.assertTrue(any('staging' in s for s in old['reasons']))

    def test_replay_and_copy_isolation(self):
        site = inputs.make_site()
        before = deepcopy(site)
        result = workings.generate(site, inputs.BUILD)
        self.assertEqual(site, before)
        self.audit(site, result)
        again = workings.generate(json.loads(inputs.canonical(site)))
        self.assertEqual(inputs.canonical(result), inputs.canonical(again))
        self.assertEqual(result, json.loads(inputs.canonical(result)))
        result['abandoned']['edges'][0]['path'][0][0] += 1
        result['abandoned']['stops'].clear()
        result['untouched']['nodes']['west'].clear()
        self.assertEqual(result['working'], again['working'])
        self.assertEqual(site, before)

    def test_simultaneous_contact_and_costs(self):
        site = ridge()
        result = workings.generate(site)
        self.audit(site, result)
        work = result['working']
        left, right = work['edges']
        self.assertEqual(left['b'], right['b'])
        self.assertEqual(work['nodes'][left['b']], [80, 20, -100])
        for e in work['edges']:
            self.assertEqual(e['seconds']['foot'], [80, 90])
        for side in ('west', 'east'):
            self.assertIn('shared station', work['stops'][side])
        self.assertEqual(result['abandoned']['block'],
                         dict(id='staging', edge=left['id'], index=1))

    def test_turn_toward_clay_and_keep_blind_tail(self):
        site = ridge()
        # A rich spur at x=60 takes the west face north before east arrives.
        # Remaining straight earns 12000, turning earns 16000 - 2000.
        for row in (0, 1):
            idx = row*17 + 6
            site['terrain']['bed_cm'][idx] = 500
            site['clay']['richness'][idx] = 100
        result = workings.generate(site)
        self.audit(site, result)
        work = result['working']
        west = work['crews']['west']
        self.assertEqual(west['path'][-1], [60, 0, -100])
        self.assertEqual(west['scores'][6], 14000)
        self.assertEqual(len(work['edges']), 3)
        first, tail, east = work['edges']
        self.assertEqual(first['b'], tail['a'])
        self.assertEqual(first['b'], east['b'])
        self.assertIn('shared station', work['stops']['east'])
        self.assertNotIn('shared station', work['stops']['west'])

    def test_budget_near_miss_and_independence(self):
        site = ridge([0] + [500]*14 + [0])
        site['limits']['max_dig_m_per_crew'] = 80
        result = workings.generate(site)
        self.audit(site, result)
        work = result['working']
        self.assertFalse(linked(work))
        for side, x in [('west', 70), ('east', 80)]:
            self.assertIn('budget', work['stops'][side])
            self.assertEqual(work['crews'][side]['path'][-1], [x, 20, -100])
            self.assertEqual(work['crews'][side]['length_cm'], 7003)
        # Move the other entrance without changing the west face's material.
        site['nodes']['east'] = [150, 10, -500]
        self.assertEqual(workings.generate(site)['working']['crews']['west'],
                         work['crews']['west'])

    def test_entrance_cut_midpoint_and_bilinear_yield(self):
        site = ridge([0, 40, 400] + [500]*13 + [0])
        # First midpoint (5,20). Top of soil = 20, floor = -30.
        # Bilinear richness between 0,80 and 20,100 is 20 at (1/8,1/2).
        site['clay'].update(step_m=40, cols=5, rows=2,
                            richness=[0,80,60,60,60, 20,100,60,60,60])
        result = workings.generate(site)
        self.audit(site, result)
        west = result['working']['crews']['west']
        self.assertEqual(west['yield_index'][0], 50*20)
        self.assertEqual(west['roof_cm'][1:3], [-100, 300])
        self.assertEqual(west['path'][1], [10, 20, -60])

    def test_cover_cannot_lapse_or_stay_exposed(self):
        for first, count in [([0, 500, 149], 1), ([0, 20, 30, 149], 2)]:
            site = ridge(first + [500]*12 + [0])
            result = workings.generate(site)
            self.audit(site, result)
            work = result['working']
            self.assertIn('cover', work['stops']['west'])
            self.assertEqual(len(work['crews']['west']['scores']), count)

    def test_no_excavation_no_block(self):
        for site, cause in [(ridge(richness=0), 'clay'),
                            (ridge([0]+[-61]*15+[0]), 'Grade')]:
            result = workings.generate(site)
            self.audit(site, result)
            work = result['working']
            self.assertEqual(work['edges'], [])
            self.assertIsNone(result['abandoned']['block'])
            self.assertTrue(all(cause in s for s in work['stops'].values()))

    def test_short_exposed_work_and_grade_limit(self):
        site = ridge([0, 40] + [500]*13 + [40, 0])
        site['limits'].update(max_grade_per_mille=20, max_dig_m_per_crew=11)
        result = workings.generate(site)
        self.audit(site, result)
        self.assertEqual(len(result['working']['edges']), 2)
        for crew in result['working']['crews'].values():
            self.assertEqual(crew['length_cm'], 1001)
            self.assertEqual(crew['path'][1][2], -20)
        self.assertIsNone(result['abandoned']['block'])

    def test_zero_budget(self):
        site = ridge()
        site['limits']['max_dig_m_per_crew'] = 0
        result = workings.generate(site)
        self.audit(site, result)
        self.assertTrue(all('budget' in text for text in result['working']['stops'].values()))
        self.assertEqual(result['working']['edges'], [])

    def test_bad_grid(self):
        site = ridge()
        site['clay']['richness'].pop()
        with self.assertRaises(ValueError):
            workings.generate(site)

    def test_frozen_sample(self):
        counts = Counter()
        rejected = []
        for seed in inputs.SEEDS:
            with self.subTest(seed=seed):
                site = inputs.make_site(seed)
                if site['rejection']:
                    rejected.append(seed)
                    with self.assertRaisesRegex(ValueError, site['rejection']):
                        workings.generate(site)
                    continue
                result = workings.generate(site)
                self.audit(site, result)
                work = result['working']
                counts['joined' if linked(work) else 'disconnected'] += 1
                counts['empty'] += not work['edges']
                counts['staging'] += result['abandoned']['block'] is not None
        self.assertEqual(rejected, [9, 44, 57, 58])
        self.assertEqual(counts['joined'] + counts['disconnected'], len(inputs.SEEDS)-len(rejected))
        print('Excavation sample:', dict(counts), 'terrain rejections:', rejected)


if __name__ == '__main__':
    unittest.main()
