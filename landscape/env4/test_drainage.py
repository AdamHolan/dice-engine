"""Check ENV4 against the pinned kiln ledger and independent volume and trip counts."""
from collections import Counter
import json
from pathlib import Path
import sys
import unittest

import drainage as d

BUILD = d.inputs.BUILD


def gallery(heights):
    path = [[10*i, 0, z] for i, z in enumerate(heights)]
    return dict(nodes=dict(west=path[0], east=path[-1]),
                edges=[dict(id='cut', path=path, width_cm=100)])


class Storage(unittest.TestCase):
    def test_sloped_floor_and_spill(self):
        # Two 10 m ramps, one metre wide. Half depth wets half the length.
        cut = gallery([100, 0, 100])
        self.assertEqual(d.volume_l(cut['edges'], 0), 0)
        self.assertEqual(d.volume_l(cut['edges'], 50), 2500)
        self.assertEqual(d.volume_l(cut['edges'], 100), 10000)
        self.assertEqual(d.volume_l(cut['edges'], 110), 12000)
        self.assertEqual(d.volume_l(gallery([0, 0])['edges'], 1), 100)
        self.assertEqual(d.basin(cut, 100)['closes_at_l'], {'cut': 10000})
        self.assertFalse(d.basin(cut, 101)['closes_at_l'])
        self.assertEqual(d.basin(gallery([80, 0, 100]), 50)['capacity_l'], 7200)
        with self.assertRaises(ValueError):
            d.basin(gallery([100, 0, 20, 0, 100]), 10)

    def test_closure_and_partial_batch(self):
        bowl = d.basin(gallery([100, 0, 100]), 50)
        self.assertFalse(d.wet_step(bowl, 0, 2499, False)['closed'])
        self.assertEqual(d.wet_step(bowl, 2499, 1, False)['closed'], ['cut'])
        cycle = d.wet_step(bowl, 2499, 2, True)
        self.assertEqual((cycle['held_l'], cycle['pumped_l'], cycle['labor_s']), (0, 2501, 251))
        overflow = d.wet_step(bowl, 2000, 15000, True)
        self.assertEqual((overflow['spill_l'], overflow['pumped_l']), (7000, 10000))
        # A late restart cannot automatically restore the passage.
        high = dict(capacity_l=60000, closes_at_l=dict(cut=30000))
        self.assertEqual(d.wet_step(high, 45000, 0, True)['closed'], ['cut'])


class Comparison(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = json.loads((BUILD / 'env3' / 'results.json').read_bytes())['rows']
        cls.raw = (BUILD / 'env4' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.sites = cls.data['sites']

    def test_selection_and_replay(self):
        active = [r for r in self.source if 'runs' in r and r['runs']['early']['cleared_day']]
        self.assertEqual([s['seed'] for s in self.sites], [r['seed'] for r in active])
        self.assertEqual(Counter(s['origin'] for s in self.sites), {'early only': 6, 'always': 15})
        self.assertEqual(self.raw, (d.inputs.canonical(d.experiment(BUILD)) + '\n').encode())
        for s in self.sites:
            row = self.source[s['seed']]
            self.assertEqual((s['site'], s['origin']), (row['site'], row['outcome']))
            for step in s['fixed']['log']:
                self.assertEqual(step['route'], row['runs']['early']['final_route'])
                self.assertEqual((step['gallery_trips'], step['held_l'], step['labor_s']), (3, 0, 0))

    def test_water_access_and_labor(self):
        for s in self.sites:
            row = self.source[s['seed']]
            dry = row['runs']['early']['final_route']
            for t in s['trials']:
                bowl = t['basin']
                for policy in ('neglect', 'maintain'):
                    arm = t[policy]
                    self.assertEqual(len(arm['log']), 8)
                    held = total = through = work = 0
                    for step in arm['log']:
                        arrived = held + 15000
                        self.assertEqual(step['inflow_l'], 15000)
                        self.assertEqual(step['spill_l'], max(0, arrived - bowl['capacity_l']))
                        due = any(arrived >= v for v in bowl['closes_at_l'].values())
                        pumped = 15000 if due and policy == 'maintain' else 0
                        self.assertEqual(step['pumped_l'], pumped)
                        held = arrived - step['spill_l'] - pumped
                        self.assertEqual(step['held_l'], held)
                        self.assertGreaterEqual(held, 0)
                        closed = sorted(k for k, v in bowl['closes_at_l'].items() if v <= held)
                        self.assertEqual(step['closed'], closed)
                        if closed:
                            self.assertEqual([l['legs'] for l in step['route']['trips']],
                                             [['s_road'], ['s_road']])
                            times = row['blocked_s']
                        else:
                            self.assertEqual(step['route'], dry)
                            times = row['restored_s']
                        self.assertEqual([l['seconds'] for l in step['route']['trips']], times)
                        self.assertEqual(step['gallery_trips'], 0 if closed else 3)
                        self.assertEqual(step['labor_s'] * 10, pumped)
                        self.assertGreaterEqual(step['spare_s'], 0)
                        self.assertEqual(step['spare_s'] + step['labor_s'] + 3 * sum(times), 7200)
                        through += step['gallery_trips']
                        work += step['labor_s']
                        total += step['spare_s']
                    self.assertEqual((arm['gallery_trips'], arm['pump_s'], arm['spare_s']),
                                     (through, work, total))

    def test_break_even_and_cost_sensitivity(self):
        for s in self.sites:
            saving = self.source[s['seed']]['saving_s']
            for t in s['trials']:
                cost = t['maintain']['pump_s']
                added = t['maintain']['gallery_trips'] - t['neglect']['gallery_trips']
                self.assertEqual(added, t['lost_trips'])
                self.assertEqual(t['gain_s'], added * saving - cost)
                self.assertEqual(t['single_gain_s'], added // 3 * saving - cost)
                feasible = range(1, t['max_matched_trips'] + 1)
                first = next((n for n in feasible if n * (added // 3) * saving > cost), None)
                self.assertEqual(t['min_trips'], first)
                self.assertLessEqual(t['single_gain_s'], 0)
        self.assertEqual([(r['lps'], r['net_s']) for r in self.data['rates']],
                         [(9, -17776), (10, -1410), (11, 11918)])
        with self.assertRaises(ValueError):
            d.rate_check(self.sites, 1)

    def test_survival_and_tails(self):
        for i, (limit, kept, gains) in enumerate([(30, [77], 8), (20, [77], 8), (40, [69, 77], 7)]):
            trials = {s['seed']: s['trials'][i] for s in self.sites}
            self.assertTrue(all(t['limit_cm'] == limit for t in trials.values()))
            self.assertTrue(all(t['maintain']['gallery_trips'] == 24 for t in trials.values()))
            self.assertEqual([k for k, t in trials.items() if not t['neglect']['first_loss']], kept)
            self.assertEqual(sum(t['gain_s'] > 0 for t in trials.values()), gains)
        tails = [s for s in self.sites if s['without_tail_storage']]
        self.assertEqual([s['seed'] for s in tails], [17, 87])
        for s in tails:
            trial, reduced = s['trials'][0], s['without_tail_storage']
            full = min(trial['basin']['closes_at_l'].values())
            self.assertEqual(full - min(reduced['basin']['closes_at_l'].values()), 15600)
            self.assertEqual((trial['neglect']['first_loss'], reduced['first_loss']), (5, 4))
        base = [s['trials'][0] for s in self.sites]
        self.assertEqual(sum(t['neglect']['gallery_trips'] for t in base), 210)
        self.assertEqual(sum(t['maintain']['pump_s'] for t in base), 147000)
        for s in self.sites:
            if s['origin'] == 'early only':
                self.assertLess(s['trials'][0]['gain_s'], 0)
                self.assertEqual(s['trials'][0]['neglect']['log'][-1]['gallery_trips'], 0)


if __name__ == '__main__':
    if len(sys.argv) > 1:
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
