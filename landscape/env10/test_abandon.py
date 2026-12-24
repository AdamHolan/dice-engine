"""ENV10. Check choices independently of the grouped replay."""
from collections import Counter
from copy import deepcopy
from fractions import Fraction
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import abandon as a

BUILD = a.r.inputs.BUILD


class Abandon(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env10' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.old = json.loads((BUILD / 'env9' / 'results.json').read_bytes())
        cls.sites = a.r.placements(BUILD)

    def test_only_deposit_memory(self):
        altered = deepcopy(self.sites)
        for cases in altered.values():
            for case in cases.values():
                del case['options'], case['first_blocked'], case['first_wet']
        self.assertEqual(a.memories(BUILD, altered), self.data['clearance_cm'])
        levels = json.loads((BUILD / 'env5' / 'results.json').read_bytes())['sites']
        for site in levels:
            key = str(site['seed'])
            if key in self.sites:
                water = site['trials'][0]['neglect'][3]['level_um']
                for name in ('high', 'deep'):
                    far = self.sites[key][name]['place']['far_um']
                    self.assertEqual(self.data['clearance_cm'][key][name], (far-water)//10000)

    def test_boundaries_and_integer_ceilings(self):
        # Exact water contact stays dry. Exactly 30 cm is impassable.
        self.assertEqual(a.offer(5, 1, a.Belief(rises=(5,))), 32)
        self.assertEqual(a.offer(1, 2, a.Belief(rises=(15,))), 8)
        self.assertEqual(a.offer(0, 2, a.Belief(rises=(15,))), 0)
        for place, plans in self.data['max_wage'].items():
            for name, table in plans.items():
                if name == 'fixed':
                    self.assertIsNone(table)
                    continue
                rule = self.data['rules'][name]
                for seed, limits in table.items():
                    cm = self.data['clearance_cm'][seed][place]
                    for day, limit in enumerate(limits, 1):
                        values = []
                        for rate in rule['rises']:
                            depth = day*rate - (0 if rule['forget'] else cm or 0)
                            values.append(32 if cm is None or depth <= 0 else
                                          0 if depth >= 30 else 4*rule['wet'])
                        mean = Fraction(sum(values), len(values))
                        for wage in range(8, 15):
                            self.assertEqual(wage <= limit, mean >= wage if rule['ties'] else mean > wage)

    def test_unseen_futures_cannot_change_departure(self):
        window = self.old['windows'][0]
        groups, _ = a.group(window)
        altered = deepcopy(self.sites)
        for cases in altered.values():
            for opt in cases['high']['options'][1:]:
                opt['outcome'] = 'left'
        for copies in groups.values():
            for totals in copies.values():
                totals['resources'] += 100000
        row = a.score(groups, altered, self.data['max_wage']['high']['remembered'], 'high', 8,
                      window['uniform']['0'])
        self.assertEqual(row['went']['left'], 2956)
        self.assertEqual(row['declined']['left'], 4714)
        self.assertEqual(row['declined']['still_usable'], 0)

    def test_fixed_and_all_partitions(self):
        for w, old in zip(self.data['windows'], self.old['windows'], strict=True):
            for place, plans in w['placements'].items():
                for name, variants in plans.items():
                    for wet, row in variants.items():
                        yes, no = row['went'], row['declined']
                        self.assertEqual(yes['shifts'], variants['0']['went']['shifts'])
                        self.assertEqual(no['wages'], variants['0']['declined']['wages'])
                        if name == 'fixed' or place == 'surface':
                            self.assertEqual(no['shifts'], 0)
                        expected = dict(old['placements'][place][wet], **old['physical'][place])
                        self.assertEqual(w['unavailable'], expected.pop('no_trip'))
                        for key, value in expected.items():
                            self.assertEqual(yes[key]+no[key], value)
                        self.assertLessEqual(no['still_usable'], no['usable'])
                        self.assertEqual(yes['resources'] - expected['resources'], row['change']['resources'])
                        self.assertEqual(yes['added']-yes['relieved'] - expected['added']
                                         + expected['relieved'], row['change']['short_days'])

    def test_owner_by_owner(self):
        # Quarter survives. Reconstruct from individual wages and raw depths.
        for w, old in zip(self.data['windows'], self.old['windows'], strict=True):
            for place in ('high', 'deep'):
                counts = Counter()
                for seed, cases in self.sites.items():
                    height = self.data['clearance_cm'][seed][place]
                    opts = cases[place]['options']
                    for pop in old['populations']:
                        for trip in pop['trips']:
                            if trip is None:
                                continue
                            day = trip['day'] - old['deposit']
                            estimates = [day*rate - height for rate in (5, 10, 15)]
                            value = sum(32 if cm <= 0 else 8 if cm < 30 else 0 for cm in estimates)
                            if value > 3 * trip['wage']:
                                continue
                            counts['shifts'] += 1
                            counts['wages'] += trip['wage']
                            depth = opts[day]['depth_um']
                            counts['usable'] += depth < 300000
                            counts['still_usable'] += opts[-1]['depth_um'] < 300000
                            index = 0 if depth >= 300000 else 1 if depth else 3
                            counts['resources'] += trip['outcomes'][index]['resources']
                actual = w['placements'][place]['remembered']['2']['declined']
                for key, value in counts.items():
                    self.assertEqual(actual[key], value)

    def test_missed_dry_returns(self):
        arms = self.data['windows'][0]['placements']['high']['remembered']
        self.assertEqual(arms['2']['declined']['dry'], 2)
        self.assertEqual(arms['2']['change']['resources'], 10244)
        self.assertEqual(arms['4']['change']['resources'], -19406)
        self.assertEqual(self.sites['21']['high']['options'][4]['outcome'], 'dry')
        self.assertEqual(self.data['max_wage']['high']['remembered']['21'][3], 13)
        for seed, i, gain in [(1, 46, 14), (4, 10, 12)]:
            pop = next(z for z in self.old['windows'][0]['populations'] if z['seed'] == seed)
            t = pop['trips'][i]
            self.assertEqual((t['day'], t['wage'], t['outcomes'][3]['resources']), (36, 14, gain))

    def test_deep_threshold(self):
        deep = self.data['windows'][0]['placements']['deep']
        for name, expected in [('fixed', 7670), ('remembered', 0), ('tie_go', 1090),
                               ('slower', 7620), ('no_stall', 0), ('half', 7250)]:
            self.assertEqual(deep[name]['2']['went']['shifts'], expected)

    def test_replay(self):
        text = a.r.inputs.canonical(a.experiment(BUILD)) + '\n'
        self.assertEqual(sha256(text.encode()).digest(), sha256(self.raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
