"""Checks of the native payroll, independent shift arithmetic and route comparisons."""
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import staffing as s

BUILD = s.inputs.BUILD


class Staffing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env12' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.orders = s.load(BUILD, 'env11', s.ENV11)
        cls.rows = [row for sample in cls.data['samples'].values() for row in sample['rows']]

    def test_paired_inputs(self):
        self.assertEqual(len(self.data['sites']), 82)
        self.assertEqual(self.data['excluded'], self.orders['excluded'])
        self.assertEqual(len(self.rows), 700)
        for name, sample in self.data['samples'].items():
            expected = self.orders['samples'][name]['trials'][0]
            self.assertCountEqual([(p['seed'], p['first'], k, p[k]) for p in expected['pairs']
                                   for k in ('original', 'bridge')],
                                  [(r['seed'], r['first'], r['layout'], r['notice']) for r in sample['rows']])
            for layout, totals in sample['totals'].items():
                self.assertEqual(totals['guaranteed']['open'], expected[layout+'_open'])

    def test_all_assignments(self):
        for r in self.rows:
            west, east = r['workers']
            self.assertNotEqual(west, east)
            wages = dict(zip(r['workers'], r['wages']))
            for key, order in [('west', [west]), ('relief', [west, east]), ('east', [east])]:
                run = r[key]
                self.assertEqual(run['away'][0], r['away'][0])
                self.assertEqual(len(run['away']), 12)
                workers = [next((i for i in order if i not in busy), None) for busy in run['away']]
                self.assertEqual(workers, run['shifts'])
                self.assertEqual(run['displaced'], sum(wages.get(i, 0) for i in workers))
                # Net change also includes days on which the previous activity would
                # have displaced the wage anyway, and new commitments in the replay.
                def cost(busy):
                    return sum(wages[i] for day in busy for i in day)
                self.assertEqual(run['earned_loss'], run['displaced'] + cost(run['away']) - cost(r['away']))
                self.assertEqual(run['standing'], workers.count(None))
                start = r['notice'] - 1
                self.assertEqual(run['extra'], 2*workers[start:start+3].count(None))
                fixed = [all(i in day for i in order) for day in r['away']]
                self.assertEqual(run['fixed'], dict(standing=sum(fixed), extra=2*sum(fixed[start:start+3])))

    def test_copy_at_day_24(self):
        village = s.village.Village(103, True, BUILD)
        original = village.t
        for _ in range(24):
            original.step()
        copy = s.branch(original)
        worker = s.roster(village)[0]
        self.assertFalse(s.available(copy, worker))
        with self.assertRaises(ValueError):
            s.miss_shift(copy, worker)
        for _ in range(12):
            copy.step()
        copy.validate()
        self.assertEqual(original.p.day, 24)
        for _ in range(12):
            original.step()
        for a, b, names in [(copy, original, ['accounts', 'actions', 'data', 'meetings', 'history']),
                            (copy.p, original.p, ['data', 'news', 'groups', 'sources']),
                            (copy.t, original.t, ['state'])]:
            for field in names:
                data = bytes(getattr(a, field))
                self.assertEqual(data, bytes(getattr(b, field))[:len(data)], field)

    def test_payday_and_feedback(self):
        # Separate full histories, without using branch() or calendar().
        for divert in (False, True):
            v = s.village.Village(0, False, BUILD, days=12)
            t = v.t
            i = v.job.index(12)
            stride = t.p.size//4
            self.assertEqual(i, 58)
            busy = []
            for day in range(1, 13):
                if t.accounts[4*i+3] & 255:
                    busy.append(day)
                elif divert:
                    s.miss_shift(t, i)
                t.step()
                if day == 7:
                    self.assertEqual(t.p.data[stride*i+4], 0 if divert else 84)
            t.validate()
            self.assertEqual(busy, [] if divert else [8, 9, 10, 11])
            self.assertEqual(t.p.data[stride*i+3], 0 if divert else 96)

    def test_no_forecast_or_backlog(self):
        # A standing-only decision on day 1 cannot see the loss of later shifts.
        one = (True,) + (False,)*11
        self.assertEqual(s.route(600, 250, 4, one),
                         dict(opened=1, paid=None, gain_s=-3250, post=0, yard_s=3350))
        # At 260 s/load, 12 standing loads fall short. Fourteen known loads
        # on day 5 suffice. Missing just that day leaves only 11 on day 6.
        self.assertEqual(s.route(600, 340, 5, s.FULL)['opened'], 5)
        skip = [i != 5 for i in range(1, 13)]
        self.assertIsNone(s.route(600, 340, 5, skip)['opened'])
        self.assertEqual(s.losses(5, skip), dict(standing=1, extra=2))
        self.assertIsNone(s.route(600, 340, 6, s.FULL)['opened'])
        # At exact equality 12 loads do not justify clearing.
        self.assertEqual(s.route(600, 300, 4, s.FULL)['opened'], 4)
        self.assertEqual(s.route(600, 250, 4, (False,)*12),
                         dict(opened=None, paid=None, gain_s=0, post=0, yard_s=0))
        with self.assertRaises(ValueError):
            s.route(2401, 120, 4, s.FULL)

    def test_overlap_on_both_maps(self):
        rows = [r for r in self.rows if r['seed'] == 148 and r['first'] == 1]
        self.assertEqual(len(rows), 2)
        for r in rows:
            run = r['relief']
            self.assertEqual(r['notice'], 4)
            self.assertEqual(run['shifts'], [38, 3, None, None, None] + [38]*7)
            self.assertEqual((run['standing'], run['extra']), (3, 4))
            staff = [i is not None for i in run['shifts']]
            hill = next(h for h in self.data['sites'] if h['seed'] == 23)
            outcome = s.route(hill['road'], hill['restored'], 4, staff)
            self.assertEqual(outcome['opened'], 1)
            self.assertEqual(outcome['gain_s'], 11*314 - 3600)
            self.assertIsNone(outcome['paid'])

    def test_independent_route_totals(self):
        # For the surveyed hills even peak clearance fits whenever profitable.
        # Count known and actually delivered loads from the list of work dates.
        for sample in self.data['samples'].values():
            for layout, results in sample['totals'].items():
                for key, totals in results.items():
                    opened = delayed = negative = last = gain = 0
                    for r in sample['rows']:
                        if r['layout'] != layout:
                            continue
                        notice = r['notice']
                        shifts = [1]*12 if key == 'guaranteed' else r[key]['shifts']
                        work = [d for d, i in enumerate(shifts, 1) if i is not None]
                        due = [d for d in work for _ in range(3 if notice <= d < notice+3 else 1)]
                        for hill in self.data['sites']:
                            saved = hill['road'] - hill['restored']
                            if saved <= 0:
                                continue
                            self.assertLessEqual(3600+3*hill['restored'], 7200)
                            threshold = 3600//saved + 1
                            start = next((d for d in work if 13-d + (
                                2*max(0, notice+3-d) if d >= notice else 0) >= threshold), None)
                            if start is None:
                                continue
                            opened += 1
                            delayed += start > (1 if threshold <= 12 else notice)
                            last += 12 in work
                            value = saved*sum(d >= start for d in due) - 3600
                            gain += value
                            negative += value < 0
                    self.assertEqual((opened, delayed, negative, last, gain),
                                     tuple(totals[k] for k in ('open', 'delayed', 'negative_gain',
                                                                'served_last', 'gain_s')))
                    self.assertEqual(totals['lost'], results['guaranteed']['open']-opened)

    def test_relief_and_household_cost(self):
        fills = own = family = 0
        for row in self.rows:
            w, e = row['workers']
            relief = row['relief']
            self.assertEqual(relief['short_changes'], row['west']['short_changes'])
            for i, delta in relief['short_changes']:
                self.assertEqual(i//4, w//4)
                if i == w:
                    own += delta
                else:
                    family += delta
            for a, b in zip(row['west']['shifts'], relief['shifts']):
                self.assertEqual(a == w, b == w)
                fills += b == e
        self.assertEqual((fills, own, family), (228, 31, 66))

    def test_wide_replay(self):
        replay = s.inputs.canonical(s.experiment(BUILD, wide=1)) + '\n'
        self.assertEqual(sha256(replay.encode()).digest(), sha256(self.raw).digest())


if __name__ == '__main__':
    if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
