"""Independent traffic, pump scheduling and native replay checks for ENV14."""
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import upkeep as u

BUILD = u.inputs.BUILD


class Decisions(unittest.TestCase):
    def test_threshold_and_memory(self):
        self.assertFalse(u.approve('three', [9999, 0, 0, 4500], 1500))
        self.assertTrue(u.approve('three', [0, 0, 4501], 1500))
        self.assertFalse(u.approve('one', [3000, 1500], 1500))
        self.assertTrue(u.approve('one', [0, 1501], 1500))
        self.assertFalse(u.approve('three', [3000, 3000], 1500))

    def test_no_forecast_or_restart(self):
        bowl = dict(capacity_l=70000, closes_at_l={'cut': 50000})

        def observations():
            yield from (1501, 1501, 1501, 0)
            raise AssertionError('decision read traffic after the first refusal')

        days = u.schedule(bowl, 'three', observations())
        self.assertEqual([d['labor_s'] for d in days], [0, 0, 0, 1500, 0, 0, 0, 0])
        self.assertEqual([d['held_l'] for d in days], [15000, 30000, 45000, 45000,
                                                        60000, 70000, 70000, 70000])
        self.assertEqual([bool(d['closed']) for d in days], [False]*4 + [True]*4)
        self.assertEqual(sum(d['spill_l'] for d in days), 35000)


class Upkeep(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env14' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.water = {r['seed']: r['trials'][0] for r in u.s.load(BUILD, 'env4', u.ENV4)['sites']}
        cls.public = u.s.load(BUILD, 'env13', u.ENV13)

    def test_selection(self):
        count = 0
        for name, sample in self.data['samples'].items():
            for layout, group in sample.items():
                old = self.public['samples'][name][layout]['windows']
                for w, ref in zip(group['windows'], old, strict=True):
                    self.assertEqual((w['seed'], w['first']), (ref['seed'], ref['first']))
                    for r, prev in zip(w['cases'], ref['0'], strict=True):
                        self.assertEqual((r['hill'], r['needs_order']), (prev['hill'], prev['needs_order']))
                        self.assertEqual(r['observed_s'][0] > 0, bool(prev['users']))
                        count += 1
        self.assertEqual(count, 13302)

    def test_all_decisions_and_same_trips(self):
        for sample in self.data['samples'].values():
            for group in sample.values():
                for w in group['windows']:
                    for r in w['cases']:
                        first = (self.water[r['hill']]['neglect']['first_loss'] or 9) - 1
                        seen, detours = r['observed_s'], r['neglect_detour_s']
                        self.assertEqual((len(seen), len(detours)), (8, 8))
                        self.assertEqual(seen[:first], detours[:first])
                        self.assertGreaterEqual(min(seen+detours), 0)
                        for key, days in [('neglect', first), ('maintain', 8), ('three', 3), ('one', 1)]:
                            stop = days
                            if key in ('three', 'one'):
                                stop = next((i for i in range(first, 8)
                                             if sum(seen[i-days:i]) <= days*1500), 8)
                            arm = r['policies'][key]
                            self.assertEqual(arm['days'], stop)
                            self.assertEqual(arm['pump_s'], 1500*(stop-first))
                            self.assertEqual(arm['fixed_s'], sum(t-1500 for t in detours[first:stop]))
                            if stop == first:
                                self.assertEqual(arm['actual_s'], 0)
                            if stop == 8:
                                self.assertEqual(arm, r['policies']['maintain'])

    def test_bridge_and_dry_hill(self):
        for sample in self.data['samples'].values():
            for layout, group in sample.items():
                for w in group['windows']:
                    for r in w['cases']:
                        arms = r['policies']
                        if r['hill'] == 77:
                            for arm in arms.values():
                                self.assertEqual(arm, dict(days=8, pump_s=0, actual_s=0, fixed_s=0))
                        if layout == 'bridge' or r['hill'] == 90:
                            self.assertEqual(r['observed_s'], [0]*8)
                            for key in ('three', 'one'):
                                self.assertEqual(arms[key], arms['neglect'])
                            self.assertEqual(arms['maintain']['actual_s'], -arms['maintain']['pump_s'])


def from_scratch(build, link, seed, first, duration):
    """Replay without snapshots or shared prefixes, totaling walks person by person."""
    staff = u.s.load(build, 'env12', u.x.ENV12)
    row = next(r for sample in staff['samples'].values() for r in sample['rows']
               if (r['seed'], r['first'], r['layout']) == (seed, first, 'original'))
    v = u.village.Village(seed, False, build, days=first+19)
    t = v.t
    for _ in range(first-1):
        t.step()
    for worker in row['relief']['shifts']:
        if worker is not None:
            u.s.miss_shift(t, worker)
        t.step()
    access = u.x.Access(v)
    road, street = access.menu(link['road'], 0)
    gallery, cut = access.menu(link['gallery'], 0)
    seconds, saved, actions = 0, [], []
    for day in range(8):
        shifts = t.accounts[3::4]
        t.visits = cut if day < duration else street
        t.step()
        actions.append(bytes(t.actions))
        saved.append(0)
        for i, action in enumerate(t.actions):
            slots = []
            if shifts[i] & 255 == 0:
                slots.append(0)
            if action:
                slots.append(action)
            for j in slots:
                index = 6*i+j
                a, b = road[index][0], gallery[index][0]
                saved[-1] += a-b
                seconds += b if day < duration else a
    t.validate()
    return seconds, saved, actions


class Replay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env14' / 'results.json').read_bytes()
        cls.report = json.loads(cls.raw)
        cls.links = {h['seed']: h for h in u.s.load(BUILD, 'env13', u.ENV13)['links']}

    def test_direct_replays(self):
        for seed, first, hill in [(4, 1, 97), (124, 1, 50), (111, 49, 32)]:
            case = next(r for sample in self.report['samples'].values()
                        for w in sample['original']['windows']
                        if (w['seed'], w['first']) == (seed, first)
                        for r in w['cases'] if r['hill'] == hill)
            runs = {arm['days']: from_scratch(BUILD, self.links[hill], seed, first, arm['days'])
                    for arm in case['policies'].values()}
            base, detours, actions = runs[3]
            self.assertEqual(detours, case['neglect_detour_s'])
            self.assertEqual(runs[8][1], case['observed_s'])
            for arm in case['policies'].values():
                elapsed = runs[arm['days']][0]
                self.assertEqual(arm['actual_s'], base-elapsed-arm['pump_s'])
            if seed == 4:
                changed = sum(a != b for row, other in zip(actions, runs[8][2])
                              for a, b in zip(row, other))
                self.assertEqual((changed, base-runs[8][0]), (20, 4414))
            if first == 49:
                self.assertEqual(sorted(runs), [3, 5, 7, 8])

    def test_memory_comparison(self):
        # Omit one entire seed at a time, keeping dependent windows together.
        for metric, expected in [('actual_s', -10344), ('fixed_s', 24721)]:
            by_seed = {}
            for sample in self.report['samples'].values():
                for w in sample['original']['windows']:
                    for r in w['cases']:
                        arms = r['policies']
                        delta = arms['three'][metric] - arms['one'][metric]
                        by_seed[w['seed']] = by_seed.get(w['seed'], 0) + delta
            self.assertEqual(len(by_seed), 70)
            self.assertEqual(sum(by_seed.values()), expected)
            self.assertTrue(all((expected - d)*expected > 0 for d in by_seed.values()))

    def test_wide_replay(self):
        wide = u.inputs.canonical(u.experiment(BUILD, wide=1)) + '\n'
        self.assertEqual(sha256(wide.encode()).digest(), sha256(self.raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
