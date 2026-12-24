"""Independent centimetre search and return checks for the lost cache."""
from collections import Counter
import json
from pathlib import Path
import sys
import unittest

import cache_trial as c

BUILD = c.r.inputs.BUILD


def scan(source, part, level):
    """Enumerate covered dry runs from the terrain, independent of strip clipping."""
    grid = source['terrain']

    def ground(point):
        return grid['bed_cm'][point[1] // 10 * grid['cols'] + point[0] // 10]

    for side, crew in part['crews'].items():
        run = []
        for i, (a, b) in enumerate(zip(crew['path'], crew['path'][1:])):
            for j in range(1000):
                z = (a[2]*(1000-j) + b[2]*j) * 10
                if z < level:
                    break
                top = (ground(a)*(1000-j) + ground(b)*j) * 10
                if top - z < 2500000:
                    run.clear()
                    continue
                run.append((i*1000+j, z))
                yield side, run
            else:
                continue
            break


class Placement(unittest.TestCase):
    def test_exact_fit_and_no_foresight(self):
        # Cover begins at 500 cm, and the dry patch ends at 550 cm.
        profiles = dict(west=[(100, 0), (0, 100)], east=[(100, 0), (0, 100)])
        self.assertEqual(c.choose(profiles, 450001, 30, 50), ('too short', {}))
        self.assertEqual(c.choose(profiles, 500000, 30, 50), ('no dry cover', {}))
        states = [dict(through=True, level_um=0), dict(through=False, level_um=450000)]
        early = c.trial(profiles, states, 30, 50)
        self.assertEqual(early['deposited_at'], 2)
        self.assertEqual(early['cases']['high']['place'],
                         dict(side='west', start_cm=500, end_cm=550, near_um=500000, far_um=450000))
        for future in (450000, 900000):
            later = c.trial(profiles, states + [dict(through=False, level_um=future)], 30, 50)
            for name in c.POLICIES:
                self.assertEqual(early['cases'][name]['place'], later['cases'][name]['place'])
                self.assertEqual(early['cases'][name]['options'], later['cases'][name]['options'][:1])

    def test_depth_contact_and_prior_exposure(self):
        spot = dict(near_um=600000, far_um=550000)
        run = c.returns(spot, list(enumerate([550000, 550001, 849999, 850000, 900000, 0], 1)), 30)
        self.assertEqual((run['first_wet'], run['first_blocked']), (2, 4))
        self.assertEqual([x['outcome'] for x in run['options']], ['dry','wet','wet','left','left','wet'])
        self.assertEqual([x['pull'] for x in run['options']], ['dry','wet','wet','wet','left','wet'])

    def test_reject_unmodeled_approaches(self):
        with self.assertRaises(ValueError):
            c.strip([(100, 0), (110, 50), (0, 100)], 450000, 30)
        with self.assertRaises(ValueError):
            c.strip([(100, 0), (0, 100)], 290000, 30)
        with self.assertRaises(ValueError):
            c.strip([(100, 60), (90, 0), (80, 60), (0, 60)], 450000, 30)


class History(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env6' / 'results.json').read_bytes()
        cls.rows = json.loads(cls.raw)['sites']
        cls.source = json.loads((BUILD / 'env5' / 'results.json').read_bytes())['sites']

    def test_replay(self):
        self.assertEqual(self.raw, (c.r.inputs.canonical(c.experiment(BUILD)) + '\n').encode())
        self.assertEqual([s['site'] for s in self.rows], [s['site'] for s in self.source])
        self.assertEqual(len(self.rows), 21)

    def test_exhaustive_positions_and_recovery(self):
        for row, prior in zip(self.rows, self.source, strict=True):
            source = c.r.inputs.make_site(row['seed'], BUILD)
            part = c.r.kiln.workings.generate(source, BUILD)['working']
            self.assertEqual(len(row['trials']), 9)
            for t in row['trials']:
                limit, length = t['limit_cm'], t['length_cm']
                history, = [a['neglect'] for a in prior['trials'] if a['limit_cm'] == limit]
                first = next((i for i, s in enumerate(history) if not s['through']), None)
                if first is None:
                    self.assertEqual((t['status'], t['cases']), ('no closure', {}))
                    continue
                self.assertEqual(t['closure'], first+1)
                level = history[first]['level_um']
                choices = []
                for side, run in scan(source, part, level):
                    if len(run) > length:
                        near, far = run[-length-1], run[-1]
                        choices.append(dict(side=side, start_cm=near[0], end_cm=far[0],
                                            near_um=near[1], far_um=far[1]))
                if not choices:
                    status = 'too short' if history[first]['union']['covered_dry_mm'] else 'no dry cover'
                    self.assertEqual((t['status'], t['cases']), (status, {}))
                    continue
                self.assertEqual((t['status'], t['deposited_at']), ('placed', first+1))
                self.assertEqual(set(t['cases']), {'high', 'deep', 'surface'})
                high = min(choices, key=lambda p: (-p['far_um'], p['start_cm'], p['side'] != 'west'))
                deep = min(choices, key=lambda p: (-p['start_cm'], -p['far_um'], p['side'] != 'west'))
                self.assertEqual(t['cases']['high']['place'], high)
                self.assertEqual(t['cases']['deep']['place'], deep)
                for name, case in t['cases'].items():
                    spot = case['place']
                    self.assertEqual(case['options'][0]['outcome'], 'dry')
                    wet = blocked = None
                    for opt, state in zip(case['options'], history[first:], strict=True):
                        if name == 'surface':
                            self.assertEqual((opt['outcome'], opt['depth_um']), ('dry', 0))
                            continue
                        if state['level_um'] > spot['far_um'] and wet is None:
                            wet = opt['step']
                        if state['level_um'] >= spot['far_um'] + limit * 10000 and blocked is None:
                            blocked = opt['step']
                        for key, end in [('outcome', 'end_cm'), ('pull', 'start_cm')]:
                            # Cross-check against ENV5's independent reach, except
                            # at the half-millimetre rounding boundary.
                            margin = state[spot['side']]['main_mm'] - 10 * spot[end]
                            if margin:
                                self.assertEqual(opt[key] == 'left', margin < 0)
                        if opt['outcome'] != 'left':
                            self.assertEqual(opt['outcome'], 'wet' if wet else 'dry')
                    self.assertEqual((case['first_wet'], case['first_blocked']), (wet, blocked))

    def test_primary_counts_and_sensitivity(self):
        main = [row['trials'][0] for row in self.rows]
        self.assertEqual(Counter(t['status'] for t in main),
                         {'no closure': 1, 'no dry cover': 10, 'placed': 10})
        pairs = [t['cases'] for t in main if t['cases']]
        for name, outcomes, pulled, limits in [
                ('high', {'wet': 8, 'dry': 1, 'left': 1}, 0, [8, 1, 0]),
                ('deep', {'wet': 2, 'left': 8}, 2, [9, 8, 0]),
                ('surface', {'dry': 10}, 0, [0, 0, 0])]:
            self.assertTrue(all(p[name]['options'][1]['outcome'] != 'left' for p in pairs))
            ends = [p[name]['options'][-1] for p in pairs]
            self.assertEqual(Counter(x['outcome'] for x in ends), outcomes)
            self.assertEqual(sum(x['pull'] == 'left' for x in ends), pulled)
            self.assertEqual([sum(x['depth_um'] >= n*10000 for x in ends) for n in (20,30,40)], limits)
        self.assertEqual([sum(bool(row['trials'][i]['cases']) for row in self.rows)
                          for i in range(9)], [10,10,8,12,12,12,2,3,2])


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
