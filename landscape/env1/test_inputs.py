"""SETUP-only checks. Run directly with -B. Add --sample to audit all terrain seeds."""
import hashlib
import json
import sys
import unittest

import inputs as spec

SAMPLE = '--sample' in sys.argv
if SAMPLE:
    sys.argv.remove('--sample')


class TerrainInputs(unittest.TestCase):
    def test_pin_and_replay(self):
        pin = spec.example()['sample']
        first = spec.make_site()
        second = spec.make_site(pin['demo'])
        self.assertEqual(first, second)
        self.assertEqual(first, json.loads(spec.canonical(first)))
        self.assertIsNone(first['rejection'])
        grid = first['terrain']
        self.assertEqual((grid['version'], grid['digest']),
                         (pin['terrain_version'], pin['terrain_digest']))
        self.assertEqual((first['nodes'], first['profile_cm']), (pin['nodes'], pin['profile_cm']))
        self.assertEqual(first['id'], pin['site_id'])
        payload = {k: v for k, v in first.items() if k != 'id'}
        self.assertEqual(first['id'], 'env1-' + hashlib.sha256(spec.canonical(payload).encode()).hexdigest())
        self.assertEqual((grid['cols'], grid['rows'], grid['step_m']), (161, 129, 10))
        for k in ('bed_cm', 'travel', 'water'):
            self.assertEqual(len(grid[k]), 161*129)
        # Check the profile against raw row-major offsets independent of the ridge search.
        self.assertEqual(first['profile_cm'], grid['bed_cm'][80*161+40:80*161+67])
        self.assertGreaterEqual(first['profile_cm'][13], max(first['profile_cm'][5::16]) + 400)
        self.assertEqual(first['limits']['max_dig_m_per_crew'], 110)
        self.assertEqual(first['limits']['max_grade_per_mille'], 60)
        self.assertLessEqual(spec.MIN_WIDTH_CM['foot'], first['limits']['gallery_width_cm'])
        self.assertLess(first['limits']['gallery_width_cm'], spec.MIN_WIDTH_CM['cart'])
        layer = first['clay']
        self.assertEqual((layer['bottom_cm'],layer['top_cm']), (12285,12585))
        self.assertEqual((layer['cols'],layer['rows'],layer['step_m']), (41,33,40))
        self.assertEqual(len(layer['richness']), 41*33)
        self.assertTrue(all(0 <= v <= 100 for v in layer['richness']))

    def test_sample_definition_and_rejection(self):
        pin = spec.example()['sample']
        self.assertEqual((pin['first'],pin['last'],pin['count'],pin['demo']), (0,99,100,42))
        self.assertEqual(spec.SEEDS, tuple(range(100)))
        self.assertIn(spec.DEMO, spec.SEEDS)
        for seed in [-1, True, 3.0, 2**32]:
            with self.assertRaises(ValueError):
                spec.make_site(seed)
        rejected = spec.make_site(9)
        self.assertEqual(rejected['rejection'], 'no qualifying dry ridge')
        self.assertEqual(rejected['nodes'], {})
        self.assertEqual(rejected['profile_cm'], [])
        self.assertIsNone(rejected['clay'])

    def test_all_sites(self):
        if not SAMPLE:
            self.skipTest('use --sample for full terrain preflight')
        ids, rejected = set(), []
        for seed in spec.SEEDS:
            site = spec.make_site(seed)
            self.assertEqual(site['seed'], seed)
            ids.add(site['id'])
            if site['rejection']:
                rejected.append(seed)
                continue
            grid = site['terrain']
            nodes = site['nodes']
            for x, y, z in nodes.values():
                i = y//10*grid['cols'] + x//10
                self.assertEqual(grid['bed_cm'][i], z)
                self.assertEqual(grid['water'][i], 0)
            profile = site['profile_cm']
            self.assertEqual([profile[i] for i in (0,5,21,26)],
                             [nodes[k][2] for k in ('yard','west','east','pit')])
            self.assertLessEqual(abs(profile[5] - profile[21]), 300)
            self.assertGreaterEqual(profile[13] - max(profile[5],profile[21]), 400)
            self.assertGreater(profile[6], profile[5])
            self.assertGreater(profile[20], profile[21])
        self.assertEqual(len(ids), 100)
        self.assertEqual(rejected, [9,44,57,58])


class Handoffs(unittest.TestCase):
    def setUp(self):
        data = spec.example()['worked']
        self.site, self.surface = data['site'], data['surface']
        self.histories, self.events = data['histories'], data['events']
        self.queries, self.answers = data['queries'], data['after_three_events']

    def test_shapes(self):
        spec.validate_part(self.site, self.surface, 'surface')
        spec.validate_histories(self.site, self.histories)
        self.assertNotEqual(self.site['id'], spec.example()['sample']['site_id'])
        parts = (self.surface, self.histories['abandoned'])
        self.assertEqual(set(parts[0]['nodes']) & set(parts[1]['nodes']), {'west','east'})
        for key in ('west','east'):
            self.assertEqual(parts[0]['nodes'][key], parts[1]['nodes'][key])
        self.assertEqual(self.histories['untouched']['edges'], [])
        self.assertIsNone(self.histories['working']['block'])

    def test_invalid_handoffs(self):
        for change in ({'site': 'different'}, {'nodes': {}},
                       {'edges': self.surface['edges']*2}, {'block': {'id': 'staging'}}):
            with self.assertRaises(ValueError):
                spec.validate_part(self.site, {**self.surface, **change}, 'surface')
        edge = self.surface['edges'][0]
        for patch in ({'path': edge['path'][::-1]}, {'a': 'missing'},
                      {'width_cm': 130}, {'seconds': {'foot': [0,1], 'cart': [None,None]}}):
            with self.assertRaises(ValueError):
                spec.validate_part(self.site, {**self.surface, 'edges': [{**edge, **patch}]}, 'surface')
        broken = self.histories['abandoned']
        broken['block']['index'] = 99
        with self.assertRaisesRegex(ValueError, 'obstruction position'):
            spec.validate_histories(self.site, self.histories)
        broken['block']['index'] = 1
        broken['edges'][0]['path'][1][2] += 10
        with self.assertRaisesRegex(ValueError, 'changed the excavation'):
            spec.validate_histories(self.site, self.histories)

    def test_worked_costs_in_both_directions(self):
        # Independent sums on two named paths only. No worker implementation needed.
        edges = {e['id']:e for e in self.surface['edges'] + self.histories['abandoned']['edges']}
        cut = ['s_west','b_cut','s_east']
        for direction in (0,1):
            ordered = list(reversed(cut)) if direction else cut
            start, end = ('b','a') if direction else ('a','b')
            chain = [edges[key] for key in ordered]
            road = edges['s_road']
            self.assertEqual(road[start], chain[0][start])
            self.assertEqual(road[end], chain[-1][end])
            for a,b in zip(chain,chain[1:]):
                self.assertEqual(a[end], b[start])
            self.assertEqual(road['seconds']['foot'][direction], 360)
            self.assertEqual(road['seconds']['cart'][direction], 360)
            self.assertEqual(sum(e['seconds']['foot'][direction] for e in chain), 150)
            self.assertIsNone(edges['b_cut']['seconds']['cart'][direction])
        self.assertEqual([q['actor'] for q in self.queries], ['walker','driver','resident'])
        self.assertEqual([q['mode'] for q in self.queries], ['foot','cart','foot'])
        self.assertTrue(all((q['start'],q['end'])==('yard','pit') for q in self.queries))
        fast, slow = dict(seconds=150, legs=cut), dict(seconds=360, legs=['s_road'])
        self.assertEqual(self.answers, [
            dict(possible=fast, chosen=fast, known_open=['b_cut']),
            dict(possible=slow, chosen=slow, known_open=['b_cut']),
            dict(possible=fast, chosen=slow, known_open=[])])

    def test_change_and_evidence_are_separate(self):
        self.assertEqual(json.loads(spec.canonical(self.events)), self.events)
        self.assertEqual(len({event['id'] for event in self.events}), 4)
        change, one, two, report = self.events
        self.assertEqual([e['at_s'] for e in self.events], [10,11,11,20])
        self.assertEqual(change['kind'], 'clear')
        self.assertNotIn('actor', change)
        block = self.histories['abandoned']['block']
        self.assertEqual(change['block'], block['id'])
        self.assertEqual([e['kind'] for e in (one,two,report)], ['inspect','inspect','report'])
        self.assertEqual([e['actor'] for e in (one,two,report)], ['walker','driver','resident'])
        self.assertTrue(all(e['edges']==[block['edge']] for e in (one,two,report)))
        self.assertEqual(report['from'], one['actor'])


if __name__ == '__main__':
    unittest.main()
