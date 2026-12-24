"""ENV9. Check the indexed ledger against the original population and count trips directly."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import provisions as p

BUILD = p.s.r.inputs.BUILD


class Provisions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env9' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.old = json.loads((BUILD / 'env8' / 'results.json').read_bytes())

    def test_unchanged_members_and_contacts(self):
        for wide in (0, 1):
            original = p.s.r.Economy(128, 110, 'late', build=BUILD, wide=wide)
            indexed = p.economy(110, BUILD, wide)
            for day in range(1, 49):
                if day == 35:
                    for trial in (original, indexed):
                        p.s.miss_shift(trial, 105)
                self.assertEqual(original.step(), indexed.step())
                for trial in (original, indexed):
                    trial.validate()
                self.assertEqual(bytes(original.p.data), bytes(indexed.p.data))
                self.assertEqual(bytes(original.accounts), bytes(indexed.accounts))
                self.assertEqual(bytes(original.p.news), bytes(indexed.p.news))
                self.assertEqual(bytes(original.t.state), bytes(indexed.t.state))

    def test_reconcile_provisions(self):
        trial = p.economy(110, BUILD, 0)
        for _ in range(35):
            trial.step()
        with self.assertRaises(ValueError):
            p.breakfast(trial, 105, 9)
        for amount in (0, 2, 4, 8):
            branch = p.s.fork(trial)
            _, flow = p.breakfast(branch, 105, amount)
            self.assertEqual(list(flow), [0]*104 + [amount]*4 + [0]*20)
            self.assertEqual(branch.p.day, 36)
            self.assertEqual(trial.p.day, 35)
            branch.validate(external=flow)
            flow[105] += 1
            with self.assertRaises(ValueError):
                branch.validate(external=flow)

    def test_independent_household_history(self):
        window = next(w for w in self.data['windows']
                      if w['sample'] == 'diagnostic' and w['deposit'] == 32)
        pop = next(t for t in window['populations'] if t['seed'] == 110)
        trip = pop['trips'][105]
        self.assertEqual((trip['day'], trip['wage']), (35, 14))
        # Recreate each copy from day one without the indexed path or forks.
        for amount, cash41, cash48, pending in [(None, 39, 14, 186), (0, 25, 10, 200),
                                               (2, 33, 10, 200), (4, 38, 11, 186), (8, 52, 19, 186)]:
            trial = p.s.r.Economy(128, 110, 'late', build=BUILD)
            data = trial.p.data

            def total(field):
                return sum(data[104*16+field:108*16:16])

            for day in range(1, 49):
                if day == 35 and amount is not None:
                    trial.accounts[4*105+3] |= 1
                    trial.assigned += 1
                if day == 36 and amount:
                    for i in range(104, 108):
                        data[i*16+6] += amount
                if day == 41:
                    self.assertEqual(total(6), cash41)
                trial.step()
            self.assertEqual((total(6), total(3) - total(4)), (cash48, pending))
            if amount is not None:
                out = next(o for o in trip['outcomes'] if o['portion'] == amount)
                self.assertEqual((out['cash'], out['resources']), (cash48-14, cash48+pending-200))
                self.assertEqual(out['added'], [[41, 104], [41, 107]] if amount == 0 else [])

    def test_fixed_departures_and_empty_trips(self):
        for w in self.data['windows']:
            old = self.old[w['sample']]
            index = next(i for i, v in enumerate(old['windows']) if v['deposit_day'] == w['deposit'])
            for pop, prior in zip(w['populations'], old['populations'], strict=True):
                self.assertEqual(pop['seed'], prior['seed'])
                changes = {(c['owner'], c['day']): c for c in prior['changes']}
                for i, row in enumerate(prior['windows'][index]):
                    trip = pop['trips'][i]
                    if row['reserve'] is None:
                        self.assertIsNone(trip)
                        continue
                    self.assertEqual(trip['day'], w['deposit'] + row['reserve'])
                    empty = changes[i, trip['day']]
                    self.assertEqual([o['portion'] for o in trip['outcomes']], [0, 2, 4, 8])
                    for key in ('added', 'relieved'):
                        self.assertEqual(trip['outcomes'][0][key], empty[key])

    def test_same_trip_against_empty_return(self):
        for w in self.data['windows']:
            counts = {size: Counter() for size in w['versus_empty']}
            for pop in w['populations']:
                prior = next(x for x in self.old[w['sample']]['populations'] if x['seed'] == pop['seed'])
                for i, trip in enumerate(pop['trips']):
                    if trip is None:
                        continue

                    def shortages(out):
                        events = set(map(tuple, prior['baseline']))
                        events.difference_update(map(tuple, out['relieved']))
                        events.update(map(tuple, out['added']))
                        return {(day, j) for day, j in events if j//4 == i//4}

                    empty = trip['outcomes'][0]
                    before = shortages(empty)
                    for out in trip['outcomes']:
                        after = shortages(out)
                        total = counts[str(out['portion'])]
                        total['prevented'] += len(before - after)
                        total['introduced'] += len(after - before)
                        delta = out['resources'] - empty['resources']
                        total['resources'] += delta
                        total['ahead' if delta > 0 else 'behind' if delta < 0 else 'even'] += 1
            for size, row in counts.items():
                self.assertEqual(row, Counter(w['versus_empty'][size]))

    def test_more_supplies_can_change_later_work(self):
        for portion, away, paycheck, cash in [(4, 3, 226, 38), (8, 5, 206, 26)]:
            t = p.economy(108, BUILD, 0)
            expeditions = 0
            for day in range(1, 49):
                if day == 35:
                    p.s.miss_shift(t, 3)
                if day == 36:
                    _, flow = p.breakfast(t, 3, portion)
                else:
                    t.step()
                if 35 <= day < 42:
                    expeditions += t.t.state[4:40:10].count(2)
                if day == 35:
                    paid = sum(t.p.data[4:64:16])
                if day == 42:
                    self.assertEqual(expeditions, away)
                    self.assertEqual(sum(t.p.data[4:64:16]) - paid, paycheck)
                if day == 47:
                    self.assertEqual(sum(t.p.data[6:64:16]), cash)
                    before = sum(t.p.data[7:64:16])
            self.assertEqual(sum(t.p.data[7:64:16]) - before, 2 if portion == 8 else 0)
            t.validate(external=flow)

    def test_recount_each_site(self):
        sites = json.loads((BUILD / 'env6' / 'results.json').read_bytes())['sites']
        cases = [s['trials'][0]['cases'] for s in sites if s['trials'][0]['cases']]
        for w in self.data['windows']:
            for place, variants in w['placements'].items():
                for wet, summary in variants.items():
                    totals = Counter()
                    for pop in w['populations']:
                        for i, trip in enumerate(pop['trips']):
                            if trip is None:
                                totals['no_trip'] += len(cases)
                                continue
                            shift = trip['day'] - w['deposit']
                            for case in cases:
                                opt = case[place]['options'][shift]
                                size = 0 if opt['depth_um'] >= 300000 else (
                                    int(wet) if opt['depth_um'] > 0 else 8)
                                out = next(o for o in trip['outcomes'] if o['portion'] == size)
                                value = out['resources']
                                totals['ahead' if value > 0 else 'behind' if value < 0 else 'even'] += 1
                                totals['resources'] += value
                                totals['cash'] += out['cash']
                                totals['supplied'] += 4*size
                                for key in ('added', 'relieved'):
                                    local = sum(j//4 == i//4 for _, j in out[key])
                                    totals[key] += local
                                    totals[key + '_trips'] += bool(local)
                                    totals[key + '_outside'] += len(out[key]) - local
                    self.assertEqual(Counter(summary), totals)

    def test_wide_replay(self):
        text = p.s.r.inputs.canonical(p.experiment(BUILD, wide=1)) + '\n'
        self.assertEqual(sha256(text.encode()).digest(), sha256(self.raw).digest())

    def test_primary_and_later_deposits(self):
        self.assertEqual([(w['sample'], w['deposit']) for w in self.data['windows']],
                         [('matched', 32), ('matched', 35), ('diagnostic', 32), ('diagnostic', 35)])
        early, late, extra, later = self.data['windows']
        for w, ahead in [(early, [52, 159, 598, 727]), (late, [31, 135, 575, 693]),
                         (extra, [480, 1702, 6271, 7595]), (later, [276, 1337, 5993, 7207])]:
            self.assertEqual([w['uniform'][k]['ahead'] for k in ('0', '2', '4', '8')], ahead)
        self.assertEqual([extra['uniform'][k]['added'] for k in ('0', '2', '4', '8')], [27, 20, 12, 18])
        self.assertEqual(extra['versus_empty']['8']['prevented'], 35)
        self.assertEqual(extra['versus_empty']['8']['introduced'], 13)


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
