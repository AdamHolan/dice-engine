"""SETUP checks only. The only native operation here is original terrain generation."""
from hashlib import sha256
from pathlib import Path
import unittest
from unittest.mock import patch

import pairs


class PairInputs(unittest.TestCase):
    def test_imports_and_demo(self):
        old = pairs.HERE.parent / 'env1'
        self.assertEqual(Path(pairs.baseline.__file__).resolve(), old / 'experiment.py')
        self.assertEqual(Path(pairs.inputs.__file__).resolve(), old / 'inputs.py')
        p = pairs.make_pair()
        self.assertEqual(p['seed'], 42)
        self.assertEqual(p['aligned']['id'], pairs.inputs.example()['sample']['site_id'])
        self.assertEqual(p['shifted']['nodes']['east'], [610, 810, 12540])
        self.assertEqual(p, pairs.make_pair(42))

    def test_isolation(self):
        p = pairs.make_pair(42)
        a, b = p['aligned'], p['shifted']
        b['clay']['richness'][0] += 1
        b['terrain']['bed_cm'][0] += 1
        b['limits']['max_grade_per_mille'] += 1
        b['nodes']['west'][0] += 10
        self.assertEqual(a, pairs.inputs.make_site(42))
        for bad in (-1, True, 1.5, 2**32):
            with self.assertRaises(ValueError):
                pairs.make_pair(bad)

    def test_screen_boundaries(self):
        g = dict(cols=3, rows=3, step_m=10, bed_cm=[0]*9, water=[0]*9)
        site = dict(terrain=g, nodes={'west': [0,10,0], 'east': [20,10,0]})
        def check(z, left, wet=None, offset=10):
            g['bed_cm'][7:] = [left, z]
            g['water'] = [int(i == wet) for i in range(9)]
            return pairs._candidate(site, offset)
        for z in (-300, 300):
            self.assertEqual(check(z, z+1), ([20,20,z], None))
        for args, reason in [((301,302),'300 cm'), ((-301,-300),'300 cm'),
                             ((40,40),'rise'), ((40,39),'rise'),
                             ((40,41,8),'mouth under water'), ((40,41,7),'neighbor under water'),
                             ((40,41,None,20),'outside'), ((40,41,None,-20),'outside')]:
            point, why = check(*args)
            self.assertIsNone(point)
            self.assertIn(reason, why)

    def test_sample(self):
        identities, rejected, offsets = [], [], []
        forbidden = AssertionError('terrain screen cannot depend on simulated results')
        with patch.object(pairs.baseline, 'evaluate', side_effect=forbidden), \
             patch.object(pairs.baseline.workings, 'generate', side_effect=forbidden), \
             patch.object(pairs.baseline.surface, 'generate', side_effect=forbidden), \
             patch.object(pairs.baseline.travel, 'compare', side_effect=forbidden):
            for seed, p in enumerate(pairs.iter_pairs()):
                a, b = p['aligned'], p['shifted']
                self.assertEqual((seed, seed), (p['seed'], a['seed']))
                # Check against a fresh original before comparing either arm.
                self.assertEqual(a, pairs.inputs.make_site(seed))
                identities.append([a['id'], b and b['id']])
                if a['rejection']:
                    self.assertIsNone(p['offset_m'])
                    self.assertIsNone(b)
                    rejected.append(seed)
                    continue
                dy = 10 if seed % 2 == 0 else -10
                self.assertEqual(p['offset_m'], dy)
                g = a['terrain']
                x, y, _ = a['nodes']['east']
                i = ((y+dy)//10)*g['cols'] + x//10
                z = g['bed_cm'][i]
                self.assertFalse(g['water'][i] or g['water'][i-1])
                self.assertGreater(g['bed_cm'][i-1], z)
                expected = dict(a, profile_cm=[])
                if abs(z-a['nodes']['west'][2]) > 300:
                    offsets.append(seed)
                    expected.update(nodes={}, rejection='mouth elevations differ by more than 300 cm')
                else:
                    expected['nodes'] = dict(a['nodes'], east=[x,y+dy,z])
                del expected['id']
                digest = sha256(pairs.inputs.canonical(expected).encode()).hexdigest()
                self.assertEqual(b, dict(expected, id='env1a-' + digest))
        self.assertEqual(rejected, [9,44,57,58])
        self.assertEqual(offsets, [24,33,37,70,77])
        self.assertEqual(len(identities), 100)
        self.assertEqual(len({i for row in identities for i in row if i}), 196)
        self.assertEqual(sha256(pairs.inputs.canonical(identities).encode()).hexdigest(),
                         '8303b588337a1a8534549bfe052d7c0b29dcde6f1bfa4ac6fdcc15992addcdc4')


class Example(unittest.TestCase):
    def test_independent_records(self):
        data = pairs.example()
        self.assertTrue(data['synthetic'])
        self.assertEqual(data['version'], 1)
        self.assertEqual(data['demo'], 100)
        self.assertEqual([r['seed'] for r in data['cases']], [100,101,102])
        self.assertEqual(len(data['maps']), len(data['cases']))
        self.assertTrue(all(r['seed'] not in pairs.SEEDS for r in data['cases']))
        data['cases'].clear()
        self.assertEqual(len(pairs.example()['cases']), 3)

    def test_example_geometry(self):
        record = pairs.example()['cases'][0]
        self.assertEqual(record['changed_links'], ['s_east'])
        for side in ('aligned', 'shifted'):
            view = record[side]
            n, geom = view['nodes'], view['geometry']
            self.assertEqual(n['east'][1], 30 + (record['offset_m'] if side == 'shifted' else 0))
            for key, start, end in [('s_road','yard','pit'), ('s_west','yard','west'),
                                    ('s_east','east','pit')]:
                path = view['tracks'][key]
                self.assertEqual((path[0], path[-1]), (n[start], n[end]))
            path = geom['through']
            self.assertEqual((path[0], path[-1]), (n['west'], n['east']))
            self.assertEqual(geom['contacts'], [path[2]])
            self.assertEqual(view['journeys']['staging'], path[1])
            for a,b in zip(path, path[1:]):
                self.assertEqual(sorted([abs(a[0]-b[0]),abs(a[1]-b[1])]), [0,10])
            if side == 'shifted':
                self.assertEqual(geom['turns'], [[40,30,0],[40,40,0]])
                self.assertEqual(geom['blind'], [[path[2],[40,20,0]]])
                self.assertEqual(geom['blind_turns'], [path[2]])
            else:
                self.assertFalse(geom['turns'] or geom['blind'] or geom['blind_turns'])

    def test_example_seconds(self):
        record = pairs.example()['cases'][0]
        for side, east, gallery in [('aligned',30,40), ('shifted',40,50)]:
            for direction, reverse in [('outbound',0), ('return',1)]:
                j = record[side]['journeys'][direction]
                foot = ['road', 130+6*reverse]
                cart = ['road', 170+6*reverse]
                cut = ['cut', (20+2*reverse) + gallery + (east+2*reverse)]
                self.assertEqual(j, dict(cut_s=cut[1], effect='faster', saving_s=foot[1]-cut[1],
                                         walker=[foot,cut,cut], driver=[cart]*3, resident=[foot,foot,cut]))

    def test_example_failure_states(self):
        _, offset, ridge = pairs.example()['cases']
        self.assertIsNone(ridge['shifted'])
        self.assertIsNone(ridge['offset_m'])
        self.assertTrue(ridge['aligned']['rejection'])
        self.assertTrue(offset['shifted']['rejection'])
        self.assertIsNone(offset['changed_links'])
        part = offset['aligned']
        self.assertIsNone(part['rejection'])
        self.assertNotIn('s_road', part['tracks'])
        self.assertFalse(part['geometry']['through'])
        self.assertEqual(len(part['geometry']['blind']), 2)
        for d in ('outbound','return'):
            j = part['journeys'][d]
            self.assertEqual(j['effect'], 'unreachable')
            self.assertIsNone(j['saving_s'])
            self.assertIsNone(j['cut_s'])
            for actor in ('walker','driver','resident'):
                self.assertEqual(j[actor], [None]*3)


if __name__ == '__main__':
    unittest.main()
