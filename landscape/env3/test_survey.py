"""Replay the survey and check it with simple paths and fixed contract arithmetic."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import survey
from survey import inputs, env1, kiln
from test_experiment import paths  # ENV1 simple-path oracle, independent of native routing

BUILD = inputs.BUILD
STARTS = dict(none=None, early=2, late=9)


def times(edges):
    return [min((s for s, _ in paths(edges, q)), default=None) for q in kiln.QUERIES]


class Survey(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env3' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.rows = cls.data['rows']

    def test_denominators_and_controls(self):
        self.assertEqual([r['seed'] for r in self.rows], list(range(100)))
        identities = [[r['seed'], r['site'], r.get('digest')] for r in self.rows]
        self.assertEqual(sha256(inputs.canonical(identities).encode()).hexdigest(),
                         '99463160a5ce134547def8bf41e530cfa3b5443aa71fe9e83b8803b19925f36f')
        self.assertEqual({k: v for k, v in self.data.items() if k not in ('rows', 'counts')},
                         dict(turn_cost=2000, days=12, shift_s=7200, starts=STARTS,
                              extra_daily=2, duration=3, handling_s=120, clearance_s=3600))
        self.assertEqual(self.data['counts'], Counter(r['outcome'] for r in self.rows))
        self.assertEqual(self.data['counts'], {
            'always': 15, 'early only': 6, 'never': 61, 'road over budget': 6,
            'first crossing': 4, 'no crossing': 4, 'no ridge': 4})
        for item in kiln.experiment(BUILD)['sites']:
            runs = self.rows[item['site']['seed']]['runs']
            for name, case in item['cases'].items():
                for key in runs[name].keys() & case.keys():
                    self.assertEqual(runs[name][key], case[key])

    def test_replay_and_directed_paths(self):
        replay = []
        for row in self.rows:
            with self.subTest(seed=row['seed']):
                case = env1.evaluate(inputs.make_site(row['seed'], BUILD), BUILD)
                replay.append(survey.evaluate(case, BUILD))
                if case['rejection']:
                    self.assertEqual(row['outcome'], 'no ridge')
                    self.assertNotIn('runs', row)
                    continue
                surface = case['surface']['edges']
                part = case['histories']['abandoned']
                block = part['block']['edge']
                opened = surface + part['edges']
                before = times([e for e in opened if e['id'] != block])
                after = times(opened)
                self.assertEqual(row['blocked_s'], before)
                self.assertEqual(row['restored_s'], after)
                self.assertEqual(row['gallery_s'], times([e for e in opened if e['id'] != 's_road']))
                if None not in after:
                    self.assertEqual(row['restored_peak_s'], 3 * (sum(after) + 120))
                if None in before:
                    self.assertNotIn('runs', row)
                    self.assertNotIn('saving_s', row)
                    self.assertEqual(row['outcome'], 'no crossing' if None in after else 'first crossing')
                    continue
                self.assertEqual(row['saving_s'], sum(before) - sum(after))
                self.assertEqual(row['road_peak_s'], 3 * (sum(before) + 120))
                if sum(before) > 2280:
                    self.assertEqual(row['outcome'], 'road over budget')
                    self.assertNotIn('runs', row)
                    continue
                for run in row['runs'].values():
                    events = run['events']
                    cleared = run['cleared_day']
                    self.assertEqual([e['kind'] for e in events],
                                     ['inspect', 'clear', 'inspect'] if cleared else ['inspect'])
                    for leg, q in zip(run['final_route']['trips'], kiln.QUERIES, strict=True):
                        self.assertEqual(block in leg['legs'], bool(cleared))
                        self.assertIn((leg['seconds'], leg['legs']), paths(opened, q))
        self.assertEqual(self.raw, (inputs.canonical(dict(self.data, rows=replay)) + '\n').encode())

    def test_thresholds(self):
        # Standing demand alone just ties at 300. Early notice crosses at 212.
        for saving, clears in [(211, False), (212, True), (300, True), (301, False)]:
            standing = kiln.decide(12, 1, saving, 1200, 7200)
            early = kiln.decide(17, 3, saving, 1200, 7200)
            self.assertEqual(standing == 'clear', saving > 300)
            self.assertEqual(standing == 'keep' and early == 'clear', clears)
        self.assertEqual(kiln.decide(17, 3, 212, 1201, 7200), 'defer')
        for row in self.rows:
            if 'runs' not in row:
                continue
            saving = row['saving_s']
            # The matched road cap guarantees one restored load fits on day 1.
            # A failed peak shift leaves only eight commitments after expiry.
            if saving > 300:
                expected = ('always', [1, 1, 1])
            elif saving < 212:
                expected = ('never', [None, None, None])
            elif sum(row['restored_s']) <= 1080:
                expected = ('early only', [None, 2, None])
            else:
                expected = ('deferred', [None, None, None])
            days = [row['runs'][name]['cleared_day'] for name in STARTS]
            self.assertEqual((row['outcome'], days), expected, row['seed'])

    def test_delivery_and_use(self):
        for row in self.rows:
            if 'runs' not in row:
                continue
            for name, start in STARTS.items():
                run = row['runs'][name]
                if start:
                    self.assertEqual(run['days'][:start-1], row['runs']['none']['days'][:start-1])
                self.assertEqual(len(run['days']), 12)
                balance = post = 0
                paid = None
                for day, d in enumerate(run['days'], 1):
                    extra = 2 if start and start <= day < start + 3 else 0
                    self.assertEqual((d['day'], d['standing'], d['order']), (day, 1, extra))
                    using = run['cleared_day'] is not None and day >= run['cleared_day']
                    walk = sum(row['restored_s'] if using else row['blocked_s'])
                    self.assertEqual(d['walk_s'], (1 + extra) * walk)
                    self.assertEqual(d['handling_s'], (1 + extra) * 120)
                    self.assertEqual(d['clearance_s'], 3600 if day == run['cleared_day'] else 0)
                    self.assertGreaterEqual(d['yard_s'], 0)
                    self.assertEqual(sum(v for k, v in d.items() if k.endswith('_s')), 7200)
                    balance += (1 + extra) * (sum(row['blocked_s']) - walk) - d['clearance_s']
                    if balance > 0 and paid is None:
                        paid = day
                    if using and start and day >= start + 3:
                        post += 1
                self.assertEqual(run['post_order_loads'], post if start else None)
                self.assertEqual((run['gain_s'], run['paid_day']), (balance, paid))
                self.assertEqual(balance, run['totals']['yard_s'] - run['never']['yard_s'])
                self.assertGreaterEqual(balance, 0)

    def test_excluded_capacity(self):
        rescued = [r['seed'] for r in self.rows if 'runs' not in r
                   and 'restored_peak_s' in r and r['restored_peak_s'] <= 7200]
        self.assertEqual(rescued, [43, 48, 67, 71, 88])
        self.assertEqual(self.rows[65]['restored_peak_s'], 8388)


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
