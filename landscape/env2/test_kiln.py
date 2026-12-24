"""Read the generated ledger, replay it and check the decisions independently."""
import json
from pathlib import Path
import sys
import unittest

import kiln
from kiln import inputs, travel

BUILD = inputs.BUILD


class Kiln(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env2' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.fast, cls.slow = cls.data['sites']

    def test_fresh_replay(self):
        self.assertEqual([s['site']['seed'] for s in self.data['sites']], [3, 24])
        self.assertEqual(self.data['turn_cost'], 2000)
        self.assertEqual(self.data['starts'], dict(none=None, early=2, late=9))
        self.assertEqual(self.raw, (inputs.canonical(kiln.experiment(BUILD)) + '\n').encode())
        for item in self.data['sites']:
            self.assertEqual(kiln.compare(item['site'], BUILD), item['cases'])
        self.assertEqual(self.raw, (inputs.canonical(self.data) + '\n').encode())

    def test_calendar_and_labor(self):
        for item, road in [(self.fast, 415 + 425), (self.slow, 492 + 496)]:
            for name, start in self.data['starts'].items():
                case = item['cases'][name]
                opened = item is self.fast and name == 'early'
                self.assertEqual(case['cleared_day'], 2 if opened else None)
                self.assertEqual(case['staging_left'], not opened)
                self.assertEqual([r['day'] for r in case['days']], list(range(1, 13)))
                for day, row in enumerate(case['days'], 1):
                    extra = 2 if start and start <= day < start + 3 else 0
                    self.assertEqual((row['standing'], row['order']), (1, extra))
                    walk = 297 + 305 if opened and day >= 2 else road
                    self.assertEqual(row['walk_s'], (1 + extra) * walk)
                    self.assertEqual(row['handling_s'], (1 + extra) * 120)
                    self.assertEqual(row['clearance_s'], 3600 if opened and day == 2 else 0)
                    self.assertGreaterEqual(row['yard_s'], 0)
                    self.assertEqual(sum(v for k, v in row.items() if k.endswith('_s')), 7200)
                for key, value in case['totals'].items():
                    self.assertEqual(value, sum(row[key] for row in case['days']))
                for policy in ('totals', 'immediate', 'never'):
                    t = case[policy]
                    self.assertEqual((t['standing'], t['order']), (12, 6 if start else 0))
                    self.assertEqual(sum(v for k, v in t.items() if k.endswith('_s')), 86400)
                self.assertEqual(case['never']['walk_s'], road * (18 if start else 12))

    def test_no_anticipation(self):
        for item in self.data['sites']:
            baseline = item['cases']['none']['days']
            self.assertEqual([d['committed'] for d in baseline], list(range(12, 0, -1)))
            for start in range(1, 10):
                days = kiln.run(item['site'], start, BUILD)['days']
                self.assertEqual(days[:start-1], baseline[:start-1])
                self.assertEqual([d['committed'] for d in days[start-1:start+2]],
                                 [19-start, 16-start, 13-start])
                self.assertEqual(days[start+2]['committed'], 10-start)

    def test_clearance_needs_evidence(self):
        site = self.fast['site']
        case = self.fast['cases']['early']
        events = case['events']
        self.assertEqual([e['kind'] for e in events], ['inspect', 'clear', 'inspect'])
        self.assertEqual([e['at_s'] for e in events], [0, 90000, 90000])
        for n in (1, 2, 3):
            answers = travel.compare(site['surface'], site['abandoned'], events[:n],
                                     self.data['queries'], BUILD)
            self.assertEqual([a['possible']['seconds'] for a in answers],
                             [415, 425] if n == 1 else [297, 305])
            self.assertEqual([a['chosen']['seconds'] for a in answers],
                             [415, 425] if n < 3 else [297, 305])
            actual = kiln.journey(site, 'abandoned', events[:n], BUILD)
            self.assertEqual(actual['trips'], [a['chosen'] for a in answers])
        self.assertEqual(case['final_route'], actual)
        for item in self.data['sites']:
            for run in item['cases'].values():
                if run['staging_left']:
                    self.assertEqual(run['events'], [kiln.inspect(item['site']['abandoned'])])
                    self.assertEqual([t['legs'] for t in run['final_route']['trips']],
                                     [['s_road'], ['s_road']])

    def test_open_but_slower(self):
        site = self.slow['site']
        forced = kiln.run(site, 2, BUILD, force_day=2)
        self.assertFalse(forced['staging_left'])
        self.assertEqual([t['seconds'] for t in forced['final_route']['trips']], [492, 496])
        surface = site['surface']
        approaches = dict(surface, edges=[e for e in surface['edges'] if e['id'] != 's_road'])
        cut = travel.compare(approaches, site['abandoned'], forced['events'],
                             self.data['queries'], BUILD)
        self.assertEqual([a['chosen']['seconds'] for a in cut], [506, 524])

    def test_start_date_sensitivity(self):
        for item in self.data['sites']:
            for shift_s in (7200, 5766, 5765):
                gains = {}
                for start in range(1, 10):
                    case = kiln.run(item['site'], start, BUILD, shift_s=shift_s)
                    if case['cleared_day']:
                        self.assertEqual(case['cleared_day'], start)
                        road = kiln.run(item['site'], start, BUILD, shift_s=shift_s, force_day=0)
                        gains[start] = case['totals']['yard_s'] - road['totals']['yard_s']
                expected = {1: 684, 2: 446, 3: 208} if item is self.fast and shift_s >= 5766 else {}
                self.assertEqual(gains, expected)

    def test_payback_and_capacity(self):
        self.assertEqual(kiln.decide(15, 3, 240, 722, 7200), 'keep')  # exact tie
        self.assertEqual(kiln.decide(15, 3, 241, 722, 7200), 'clear')
        site = self.fast['site']
        for start, count, cleared in [(3, 16, 3), (4, 15, None)]:
            case = kiln.run(site, start, BUILD)
            self.assertEqual(case['days'][start-1]['committed'], count)
            self.assertEqual(case['cleared_day'], cleared)
        fits = kiln.run(site, 2, BUILD, shift_s=5766)
        self.assertEqual(fits['days'][1]['action'], 'clear')
        self.assertEqual(fits['days'][1]['yard_s'], 0)
        short = kiln.run(site, 2, BUILD, shift_s=5765)
        self.assertEqual(short['days'][1]['action'], 'defer')
        self.assertIsNone(short['cleared_day'])
        self.assertEqual(short['totals']['order'], 6)
        with self.assertRaises(ValueError):
            kiln.run(site, 2, BUILD, shift_s=5765, force_day=2)

    def test_opportunity_cost_and_post_order_use(self):
        for item, gains in [(self.fast, [-744, 446, -1220]), (self.slow, [-3600]*3)]:
            for name, gain in zip(('none', 'early', 'late'), gains):
                case = item['cases'][name]
                unused = case['never']['yard_s']
                self.assertEqual(case['immediate']['yard_s'] - unused, gain)
                self.assertEqual(case['totals']['yard_s'] - unused, max(0, gain))
        days = self.fast['cases']['early']['days']
        self.assertEqual(sum(d['walk_s'] for d in days[4:]), 8 * 602)
        balance = 0
        for i, day in enumerate(days, 1):
            balance += (1 + day['order']) * 840 - day['walk_s'] - day['clearance_s']
            if i in (4, 10, 11, 12):
                self.assertEqual(balance, {4: -1458, 10: -30, 11: 208, 12: 446}[i])


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
