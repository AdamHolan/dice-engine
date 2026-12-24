"""Independent C1, conversion and ENV2 contract checks for ENV11."""
from collections import Counter
from hashlib import sha256
import json
from math import ceil
from pathlib import Path
import sys
import unittest

import orders as o

BUILD = o.inputs.BUILD


def opening(site, notice):
    """Use the known standing loads and six extra loads on the notice date."""
    saved = site['saving_s']
    if 12 * saved > 3600:
        return 1
    if notice and (13 - notice + 6) * saved > 3600:
        return notice
    return None


def date(days, target, carts):
    total = 0
    for evening, (north, south) in enumerate(days[:8], 1):
        total += 8*(ceil(north/8) + ceil(south/8)) if carts else north + south
        if total >= target * 8:
            return evening + 1
    return None


class Orders(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env11' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.hills = cls.data['hills']
        cls.samples = cls.data['samples']

    def test_notice_and_cutoff(self):
        def stop_after_notice():
            yield 1, 1
            raise AssertionError('looked beyond commitment')

        self.assertEqual(o.notice(stop_after_notice(), 2), 2)
        self.assertIsNone(o.notice([[1, 1]], 2, rounded=False))
        self.assertEqual(o.notice([[8, 8]] * 8, 16), 9)
        self.assertIsNone(o.notice([[8, 8]] * 9, 17))
        self.assertIsNone(o.notice([[0, 0]] * 12, 1))
        fake = dict(seed=0, original=dict(attendance=[[8, 0]] * 60),
                    bridge=dict(attendance=[[0, 0]] * 60))
        totals = o.compare([fake], self.hills, 1, True)
        self.assertEqual((totals['unmatched'], totals['comparisons'], totals['yard_delta_s']), (5, 0, 0))

    def test_village_freight_and_travel_control(self):
        for seed in (0, 100, 105, 114):
            sample = self.samples['original' if seed == 0 else 'additional']
            pair = next(v for v in sample['villages'] if v['seed'] == seed)
            base, bridge = [o.village.Village(seed, mode, BUILD) for mode in (False, True)]
            for v, name in [(base, 'original'), (bridge, 'bridge')]:
                v.simulate()
                for col, kitchen in enumerate((3, 5)):
                    seats = [day[col] for day in pair[name]['attendance']]
                    self.assertEqual(sum(seats), v.visits[kitchen])
                    self.assertEqual(sum((n+7)//8 for n in seats), v.loads[v.yards[kitchen], v.work[kitchen]])
            # Leave the bridge in place but give all activities their original walking cost.
            control = o.village.Village(seed, True, BUILD)
            self.assertNotEqual(control.t.visits[::3], base.t.visits[::3])
            control.t.visits[::3] = base.t.visits[::3]
            trace = sha256()
            for _ in range(60):
                control.t.step()
                trace.update(bytes(control.t.actions))
            control.t.validate()
            self.assertEqual(trace.hexdigest(), pair['original']['trace'])
            self.assertNotEqual(trace.hexdigest(), pair['bridge']['trace'])

    def test_porter_and_shift_totals(self):
        prior = json.loads((BUILD / 'env3' / 'results.json').read_bytes())['rows']
        self.assertEqual(len(self.hills), 82)
        self.assertEqual(self.data['excluded'], [dict(seed=x['seed'], reason=x['outcome'])
                                                for x in prior if 'runs' not in x])
        for site in self.hills:
            row = prior[site['seed']]
            self.assertEqual(site['site'], row['site'])
            road, restored = sum(row['blocked_s']) + 120, sum(row['restored_s']) + 120
            self.assertEqual(site['saving_s'], road - restored)
            for key, run in site['runs'].items():
                notice = None if key == 'none' else int(key)
                cleared = opening(site, notice)
                self.assertEqual(run['opened'], cleared)
                gain = yard = 0
                paid = None
                for day in range(1, 13):
                    due = 3 if notice and notice <= day < notice+3 else 1
                    cost = due*(restored if cleared and day >= cleared else road)
                    if cleared == day:
                        cost += 3600
                    self.assertLessEqual(cost, 7200)
                    yard += 7200-cost
                    gain += due*road-cost
                    if gain > 0 and paid is None:
                        paid = day
                self.assertEqual((run['yard_s'], run['gain_s'], run['paid']), (yard, gain, paid))
                if notice is None:
                    self.assertIsNone(run['post'])
                else:
                    self.assertEqual(run['post'], 10-notice if cleared else 0)

    def test_matched_pairs(self):
        for sample in self.samples.values():
            for trial in sample['trials']:
                totals = Counter()
                changes = [Counter(), Counter()]
                for pair in trial['pairs']:
                    x, y = pair['original'], pair['bridge']
                    self.assertIsNotNone(x)
                    self.assertIsNotNone(y)
                    totals['earlier'] += y < x
                    totals['later'] += y > x
                    for hill in self.hills:
                        a, b = opening(hill, x), opening(hill, y)
                        totals['original_open'] += bool(a)
                        totals['bridge_open'] += bool(b)
                        if bool(a) != bool(b):
                            changes[int(bool(a))][str(hill['seed'])] += 1
                        totals['yard_delta_s'] += hill['runs'][str(y)]['gain_s'] - hill['runs'][str(x)]['gain_s']
                self.assertEqual(trial['comparisons'], 82 * len(trial['pairs']))
                self.assertEqual(trial['standing_open'], 15 * len(trial['pairs']))
                self.assertEqual(changes, [trial['gained'], trial['lost']])
                for key, n in totals.items():
                    self.assertEqual(trial[key], n)

    def test_all_thresholds(self):
        opened = {d: {s['seed'] for s in self.hills if opening(s, d)} for d in range(2, 10)}
        for sample in self.samples.values():
            for rule, sweep in sample['sweep'].items():
                carts = rule == 'carts'
                self.assertEqual([x['carts'] for x in sweep], list(range(24, 97)))
                for trial in sweep:
                    counters = dict(first=Counter(), later=Counter())
                    pairs = []
                    for v in sample['villages']:
                        for start in range(0, 60, 12):
                            x, y = (date(v[key]['attendance'][start:start+12], trial['carts'], carts)
                                    for key in ('original', 'bridge'))
                            pairs.append(dict(original=x, bridge=y, first=start+1, seed=v['seed']))
                            row = counters['later' if start else 'first']
                            row['both'] += 1
                            row['moved'] += x != y
                            row['changed'] += opened[x] != opened[y]
                            row['gained'] += len(opened[y]-opened[x])
                            row['lost'] += len(opened[x]-opened[y])
                    for key, row in counters.items():
                        self.assertEqual(trial[key], row)
                    for t in sample['trials']:
                        if (t['carts'], t['rounded']) == (trial['carts'], carts):
                            self.assertEqual(t['pairs'], pairs)

    def test_primary_and_rounding(self):
        for name, moved in [('original', 5), ('additional', 46)]:
            t = self.samples[name]['trials'][0]
            self.assertEqual((t['rounded'], t['carts']), (True, 48))
            self.assertEqual(t['earlier'] + t['later'], moved)
            self.assertFalse(t['gained'] or t['lost'])
            for pair in t['pairs']:
                if pair['original'] != pair['bridge']:
                    self.assertEqual({pair['original'], pair['bridge']}, {4, 5})
        example = self.samples['additional']['villages'][0]
        self.assertEqual(example['seed'], 100)
        for key, day in [('original', 7), ('bridge', 6)]:
            meals = example[key]['attendance']
            self.assertEqual(sum(map(sum, meals[:5])), 733)
            self.assertEqual(o.notice(meals, 96), day)
            self.assertEqual(o.notice(meals, 96, rounded=False), 7)

    def test_later_meals_without_rounding(self):
        pop = next(v for v in self.samples['additional']['villages'] if v['seed'] == 105)
        for key, total, day in [('original', 182, 4), ('bridge', 197, 3)]:
            meals = pop[key]['attendance'][24:36]
            self.assertEqual(sum(map(sum, meals[:2])), total)
            self.assertEqual(o.notice(meals, 24, rounded=False), day)
        hill = next(x for x in self.hills if x['seed'] == 3)
        self.assertIsNone(hill['runs']['4']['opened'])
        self.assertEqual((hill['runs']['3']['opened'], hill['runs']['3']['gain_s']), (3, 208))

    def test_wide_replay(self):
        text = o.inputs.canonical(o.experiment(BUILD, wide=1)) + '\n'
        self.assertEqual(sha256(text.encode()).digest(), sha256(self.raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
