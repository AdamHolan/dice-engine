"""Independent checks for one missed shift and the ENV8 paired comparison."""
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import reserves as s

BUILD = s.r.inputs.BUILD


class Reserves(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env8' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.old = json.loads((BUILD / 'env7' / 'results.json').read_bytes())

    def test_cash_before_pay_and_payday_boundary(self):
        # A large paycheck tomorrow cannot feed four people today.
        budget = dict(members=4, cash=31, unpaid=300, scheduled=44, usual=44)
        self.assertFalse(s.affordable(34, budget, 12, forecast=True))
        budget['cash'] = 32
        self.assertTrue(s.affordable(34, budget, 12))
        # On payday the check itself can cover exactly seven days.
        budget.update(cash=0, unpaid=192)
        self.assertTrue(s.affordable(35, budget, 12))
        self.assertFalse(s.affordable(35, budget, 13, forecast=True))
        self.assertFalse(s.affordable(35, budget, 12, cost=10))

    def test_decide_before_future_exists(self):
        owner = dict(wage=10, away=[False])
        budget = dict(members=4, cash=215, unpaid=168, scheduled=44, usual=44)
        self.assertEqual(s.first_trip(owner, [budget], 0), 1)
        budget.update(cash=316, unpaid=0, scheduled=39, usual=39)
        self.assertFalse(s.affordable(36, budget, 10))
        self.assertTrue(s.affordable(36, budget, 10, forecast=True))

    def test_disposable_absence(self):
        main = s.r.Economy(128, 1, 'late', build=BUILD)
        for _ in range(32):
            main.step()
        branch = s.fork(main)
        self.assertRaises(ValueError, s.miss_shift, branch, 41)
        s.miss_shift(branch, 44)
        self.assertRaises(ValueError, s.miss_shift, branch, 44)

        def owner(field):
            slot = 44*16 + field
            return main.p.data[slot] - branch.p.data[slot]

        for day in range(33, 36):
            branch.step()
            main.step()
            main.validate()
            branch.validate()
            self.assertEqual(owner(3), 9)
            self.assertEqual(owner(4), 9 if day == 35 else 0)
            if day < 35:
                self.assertEqual(owner(6), 0)
                self.assertEqual(bytes(main.t.state), bytes(branch.t.state))

    def test_wide_replay(self):
        replay = s.r.inputs.canonical(s.experiment(BUILD, wide=1)) + '\n'
        self.assertEqual(sha256(replay.encode()).digest(), sha256(self.raw).digest())

    def test_controls_and_paired_recoveries(self):
        windows = self.data['matched']['windows']
        self.assertEqual(windows[0]['paired'], dict(opened=296, lost=0, earlier=79, later=2, same=391))
        self.assertEqual([w['arms']['reserve']['no_trip'] for w in windows], [1, 1, 0, 38, 20, 4, 1])
        for w, old in zip(windows, self.old['windows'], strict=True):
            for key in ('personal', 'household'):
                control = dict(w['arms'][key])
                control.pop('shortages')
                self.assertEqual(control, old['arms'][key])
            for arm in w['arms'].values():
                self.assertFalse(any(arm['shortages'].values()))
                self.assertEqual(arm['whole']['deep']['left'], 8 * arm['departures'][3])
                for method in ('whole', 'pull'):
                    for place in arm[method].values():
                        self.assertEqual(sum(place.values()), 7680)
                        self.assertEqual(place['no_trip'], arm['no_trip'] * 10)
        main = windows[0]['arms']['reserve']
        self.assertEqual(main['departures'], [713, 30, 22, 2])
        self.assertEqual(main['whole']['high'], dict(dry=1510, wet=6158, left=2, no_trip=10))
        self.assertEqual(main['foregone'], 8376)

    def test_day_by_day_alternatives(self):
        # Run both histories from day one without the runner's state copies.
        for seed, owner, day, target, eve, balances, expected in [
                (110, 105, 35, 104, 40, [39, 25], 1),
                (114, 32, 33, 72, 47, [33, 31], 1),
                (118, 104, 34, 106, 47, [29, 40], -1)]:
            pop = next(t for t in self.data['diagnostic']['populations'] if t['seed'] == seed)
            self.assertEqual(pop['windows'][0][owner]['reserve'], day - 32)
            change = next(c for c in pop['changes'] if c['owner'] == owner and c['day'] == day)
            trials = [s.r.Economy(128, seed, 'late', build=BUILD) for _ in range(2)]
            for now in range(1, 49):
                if now == day:
                    trials[1].accounts[4*owner+3] += 1
                    trials[1].assigned += 1
                for trial in trials:
                    trial.step()
                if now == eve:
                    start = target // 4 * 64
                    self.assertEqual([sum(t.p.data[start+6:start+64:16]) for t in trials], balances)
                if now == eve + 1:
                    counts = [t.p.data[target*16+7] for t in trials]
                    self.assertEqual(counts[1] - counts[0], expected)
                    self.assertIn([now, target], change['added' if expected > 0 else 'relieved'])
            for trial in trials:
                trial.validate()

    def test_diagnostic_counts(self):
        diagnostic = self.data['diagnostic']
        self.assertEqual([t['seed'] for t in diagnostic['populations']], list(range(100, 164)))
        self.assertEqual(sum(len(t['baseline']) for t in diagnostic['populations']), 9)
        first, later = diagnostic['windows']
        reserve = first['arms']['reserve']
        self.assertEqual(reserve['no_trip'], 9)
        self.assertEqual(reserve['shortages'], dict(added=27, added_trips=22, added_outside=6,
                                                    relieved=3, relieved_trips=3, relieved_outside=1))
        self.assertEqual(first['arms']['ten']['shortages']['added'], 0)
        self.assertEqual(later['arms']['reserve']['shortages']['added'], 0)
        self.assertEqual(later['arms']['personal']['shortages']['added_trips'], 23)


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
