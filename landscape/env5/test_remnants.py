"""Check mouth-specific access, independently sampling actual entrance cuts."""
from fractions import Fraction
import json
from pathlib import Path
import sys
import unittest

import remnants as r

BUILD = r.inputs.BUILD


def ramp():
    # Two ten-metre slopes, 1 m wide. Surface cover increases toward the centre.
    path = [[0, 0, 100], [10, 0, 0], [20, 0, 100]]
    part = dict(nodes=dict(west=path[0], east=path[-1]),
                edges=[dict(id='ramp', path=path, a='west', b='east', width_cm=100)])
    roof = dict(zip(map(tuple, path), (0, 100, 0)))
    return part, list(r.sections(part, roof, ['ramp']))


class Geometry(unittest.TestCase):
    def test_storage_inverse(self):
        part, _ = ramp()
        for litres, level in [(0, 0), (625, 25), (2500, 50), (10000, 100)]:
            self.assertEqual(r.waterline(part, litres), level)
        level = r.waterline(part, 1234)
        self.assertLessEqual(level**2, 1234)
        self.assertGreater((level + Fraction(1, 10000))**2, 1234)
        for invalid in (-1, 10001):
            with self.assertRaises(ValueError):
                r.waterline(part, invalid)

    def test_partial_slope_and_contact(self):
        _, segments = ramp()
        # At 40 cm the first 6 m are dry. Cover starts after 5 m.
        # Another 3 m can be waded up to the 30 cm limit.
        state = r.measure(segments, 40, 30)
        self.assertFalse(state['through'])
        self.assertEqual(state['west'], state['east'])
        self.assertEqual(state['west'], dict(main_mm=9000, walk_mm=9000, dry_mm=6000,
                         covered_dry_mm=1000, covered_dry_cm2=10000, zero_cover_dry_mm=6000))
        self.assertEqual(state['union']['walk_mm'], 18000)
        self.assertEqual(r.measure(segments, 50, 30)['union']['covered_dry_mm'], 0)
        # An exact touch blocks passage, even though the lost length rounds to zero.
        self.assertFalse(r.measure(segments, 30, 30)['through'])
        open_state = r.measure(segments, Fraction(29999, 1000), 30)
        self.assertTrue(open_state['through'])
        self.assertEqual(open_state['west'], open_state['union'])
        self.assertEqual(open_state['union']['walk_mm'], 20000)

    def test_branch_and_isolated_dry_floor(self):
        # Equal coordinates do not connect distinct ENV1 node IDs.
        edges = [dict(id=name, a=a, b=b, width_cm=130, path=[[x, 0, z] for x, z in path])
                 for name, a, b, path in [
                     ('left', 'west', 'hub', [(0, 100), (10, 100)]),
                     ('right', 'hub', 'east', [(10, 100), (20, 0), (30, 100)]),
                     ('tail', 'hub', 'tip', [(10, 100), (10, 100)]),
                     ('other', 'x', 'y', [(10, 100), (40, 100)])]]
        edges[2]['path'][1][1] = 10
        roof = {tuple(p): 50 for e in edges for p in e['path']}
        segments = list(r.sections(dict(edges=edges), roof, ['left', 'right']))
        state = r.measure(segments, 60, 30)
        self.assertEqual(state['west']['walk_mm'], 27000)
        self.assertEqual(state['west']['main_mm'], 17000)
        self.assertEqual(state['east']['walk_mm'], 7000)
        self.assertEqual(state['union']['covered_dry_mm'], 28000)
        self.assertEqual(r.measure(segments, 0, 30)['union']['walk_mm'], 40000)


def sample(terrain, path, level_um):
    """Walk centimetre midpoints from a mouth. Compute cover from ENV1 terrain."""
    def bed(point):
        return terrain['bed_cm'][point[1] // 10 * terrain['cols'] + point[0] // 10]

    walk = dry = covered = 0
    for a, b in zip(path, path[1:]):
        ground_a, ground_b = bed(a), bed(b)
        for i in range(1000):
            t = (i + 0.5) / 1000
            z = a[2] + t * (b[2] - a[2])
            if level_um / 10000 - z >= 30:
                return walk, dry, covered
            walk += 10
            if z >= level_um / 10000:
                dry += 10
                surface = (1-t) * ground_a + t * ground_b
                if surface - z >= 250:
                    covered += 10
    raise AssertionError('expected a submerged segment before contact')


class Ledger(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env5' / 'results.json').read_bytes()
        cls.sites = json.loads(cls.raw)['sites']
        cls.source = json.loads((BUILD / 'env4' / 'results.json').read_bytes())['sites']

    def test_replay_and_all_histories(self):
        self.assertEqual(self.raw, (r.inputs.canonical(r.experiment(BUILD)) + '\n').encode())
        self.assertEqual(len(self.sites), 21)
        for site, source in zip(self.sites, self.source, strict=True):
            self.assertEqual(site['site'], source['site'])
            fixed = site['fixed']
            self.assertTrue(fixed['through'])
            self.assertEqual(fixed['union']['main_mm'], 160000)
            length = 200000 if site['seed'] in (17, 87) else 160000
            self.assertEqual(fixed['union']['walk_mm'], length)
            self.assertEqual(fixed['union']['dry_mm'], length)
            for trial, prior in zip(site['trials'], source['trials'], strict=True):
                self.assertEqual(trial['limit_cm'], prior['limit_cm'])
                for policy in ('neglect', 'maintain'):
                    previous = fixed
                    for state, step in zip(trial[policy], prior[policy]['log'], strict=True):
                        self.assertEqual(state['held_l'], step['held_l'])
                        self.assertEqual(state['through'], bool(step['gallery_trips']))
                        for key, value in state['union'].items():
                            if state['through']:
                                self.assertEqual(value, state['west'][key])
                                self.assertEqual(value, state['east'][key])
                            else:
                                self.assertLessEqual(abs(value-state['west'][key]-state['east'][key]), 1)
                            self.assertLessEqual(value, previous['union'][key])
                        for side in ('west', 'east', 'union'):
                            floor = state[side]
                            self.assertLessEqual(floor['covered_dry_mm'], floor['zero_cover_dry_mm'])
                            self.assertLessEqual(floor['zero_cover_dry_mm'], floor['dry_mm'])
                            self.assertLessEqual(floor['dry_mm'], floor['walk_mm'])
                            self.assertLessEqual(abs(floor['covered_dry_cm2'] - 13*floor['covered_dry_mm']), 7)
                        previous = state

    def test_independent_entrance_sample(self):
        for site in self.sites:
            state = site['trials'][0]['neglect'][-1]
            if state['through']:
                self.assertEqual(site['seed'], 77)
                self.assertEqual(state, site['fixed'])
                continue
            source = r.inputs.make_site(site['seed'], BUILD)
            crews = r.kiln.workings.generate(source, BUILD)['working']['crews']
            for side in ('west', 'east'):
                sampled = sample(source['terrain'], crews[side]['path'], state['level_um'])
                for key, estimate in zip(('main_mm', 'dry_mm', 'covered_dry_mm'), sampled):
                    self.assertLessEqual(abs(state[side][key] - estimate), 10, (site['seed'], side))

    def test_cover_and_threshold_sensitivity(self):
        closed = [s for s in self.sites if not s['trials'][0]['neglect'][-1]['through']]
        self.assertEqual(len(closed), 20)
        for i, (limit, pumped) in enumerate([(30, 13), (20, 17), (40, 10)]):
            trials = {s['seed']: s['trials'][i] for s in closed}
            self.assertTrue(all(t['limit_cm'] == limit for t in trials.values()))
            dry = {k: t['neglect'][-1]['union'] for k, t in trials.items()}
            self.assertEqual([k for k, f in dry.items() if f['covered_dry_cm2']], [21])
            self.assertEqual([k for k, f in dry.items() if f['zero_cover_dry_mm']], [21, 69, 90])
            self.assertEqual(sum(t['maintain'][-1]['union']['covered_dry_mm'] > 0
                                 for t in trials.values()), pumped)
        first = [next(x for x in s['trials'][0]['neglect'] if not x['through']) for s in closed]
        self.assertEqual(sum(x['union']['covered_dry_cm2'] > 0 for x in first), 10)
        end = {s['seed']: s['trials'][0]['neglect'][-1] for s in closed}
        self.assertEqual(end[21]['west']['covered_dry_cm2'], 34895)
        self.assertTrue(all(s[m]['walk_mm'] > 0 for s in end.values() for m in r.MOUTHS))
        self.assertEqual(sum(s[m]['dry_mm'] > 0 for s in end.values() for m in r.MOUTHS), 37)


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
