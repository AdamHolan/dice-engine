"""Cross-check the E7b roster, shift choices and ENV6 retrievals."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

import return_trip as r

BUILD = r.inputs.BUILD


class ReturnTrip(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (BUILD / 'env7' / 'results.json').read_bytes()
        cls.data = json.loads(cls.raw)
        cls.primary = cls.data['windows'][0]['arms']

    def test_replay_both_layouts(self):
        for wide in (0, 1):
            output = r.inputs.canonical(r.experiment(BUILD, wide)) + '\n'
            self.assertEqual(sha256(output.encode()).digest(), sha256(self.raw).digest())

    def test_native_commitments(self):
        for pop in self.data['populations']:
            trial = r.Economy(128, pop['seed'], 'late', build=BUILD)
            for day in range(1, 43):
                if day >= 33:
                    # E7b's pending away byte is set the previous evening.
                    for person, account in zip(pop['people'], trial.accounts[3::4], strict=True):
                        self.assertEqual(person['away'][day-33], account & 255)
                trial.step()
            trial.validate()

    def test_current_shift_only(self):
        # The next day's roster does not even exist. The owner's own pay
        # cannot help the remaining three cover the household's 32 units.
        owner = dict(wage=14, away=[False])
        peers = [dict(wage=w, away=[False]) for w in (8, 10, 14)]
        self.assertEqual(r.first_shift(owner, peers, 0, 8), 1)
        for p in [owner] + peers:
            p['away'] *= 4
        peers[0]['away'][0] = True
        owner['away'][1] = True
        self.assertEqual(r.first_shift(owner, peers, 0, 8), 3)
        peers[1]['wage'] -= 1
        self.assertIsNone(r.first_shift(owner, peers, 0, 8))

    def test_wages_and_home_clusters(self):
        homes = []
        for pop in self.data['populations']:
            self.assertEqual(len(pop['homes']), 32)
            for h in pop['homes']:
                members = [p for p in pop['people'] if p['home'] == h['home']]
                self.assertEqual(len(members), 4)
                # With two workers at most 28 can be earned. Every eligible
                # owner therefore needs the first day all four are present.
                first = next((i+1 for i in range(4) if all(not p['away'][i] for p in members)), None)
                enough = 0
                for owner in members:
                    can = sum(p['wage'] for p in members if p != owner) >= 32
                    enough += can
                    actual = pop['trips'][owner['id']]['household']
                    self.assertEqual(actual, first if can else None)
                self.assertEqual(h['below_floor'], 4 - enough)
                self.assertEqual(h['schedule_only'], enough if first is None else 0)
                self.assertEqual(h['fourth_shift'], enough if first == 4 else 0)
                homes.append(h)
        self.assertEqual(Counter(h['below_floor'] for h in homes), {0:78, 1:32, 2:30, 3:10, 4:42})
        self.assertEqual(sum(h['schedule_only'] > 0 for h in homes), 2)
        self.assertEqual(sum(h['fourth_shift'] > 0 for h in homes), 4)

    def test_whole_pull_and_missing(self):
        # Recount each attempt against raw option depths, without using
        # ENV6's outcome labels or the runner's day bins.
        sites = json.loads((BUILD / 'env6' / 'results.json').read_bytes())['sites']
        cases = [s['trials'][0]['cases'] for s in sites if s['trials'][0]['cases']]
        self.assertEqual(len(cases), 10)
        for name, arm in self.primary.items():
            visits = [(p, t[name]) for pop in self.data['populations']
                      for p, t in zip(pop['people'], pop['trips'], strict=True)]
            wages = sum(p['wage'] for p, day in visits if day)
            self.assertEqual(arm['foregone'], None if name == 'immediate' else wages)
            for method, depth in [('whole', 'depth_um'), ('pull', 'near_depth_um')]:
                for location in ('high', 'deep', 'surface'):
                    totals = Counter()
                    for _, day in visits:
                        for site in cases:
                            if day is None:
                                totals['no_trip'] += 1
                                continue
                            options = site[location]['options']
                            wet = any(o['depth_um'] > 0 for o in options[:day+1])
                            blocked = options[day][depth] >= 300000
                            totals['left' if blocked else 'wet' if wet else 'dry'] += 1
                    self.assertEqual(Counter(arm[method][location]), totals)

    def test_clocks_and_controls(self):
        arms = self.primary
        self.assertEqual(arms['personal']['departures'], [729, 21, 15, 3])
        self.assertEqual(arms['household']['departures'], [372, 53, 31, 15])
        self.assertEqual([arms[k]['no_trip'] for k in ('floor7','household','floor9')], [53,297,590])
        self.assertEqual(arms['household']['foregone'], 5197)
        windows = self.data['windows']
        self.assertEqual([w['deposit_day'] for w in windows], list(range(32, 39)))
        self.assertEqual([w['arms']['household']['departures'][3] for w in windows], [15,0,9,4,9,3,6])
        for w in windows:
            self.assertEqual(w['arms']['full_peers']['no_trip'], 290)
            self.assertEqual(w['arms']['personal']['no_trip'], 0)
            for arm in w['arms'].values():
                late = arm['departures'][3]
                self.assertEqual(sum(arm['departures']) + arm['no_trip'], 768)
                self.assertEqual(arm['whole']['surface']['dry'], 10 * (768 - arm['no_trip']))
                self.assertEqual(arm['whole']['high']['left'], late)
                self.assertEqual(arm['whole']['deep']['left'], 8 * late)
                self.assertEqual(arm['pull']['deep']['left'], 2 * late)


if __name__ == '__main__':
    if len(sys.argv) > 1 and not sys.argv[1].startswith('-'):
        BUILD = Path(sys.argv.pop(1)).resolve()
    unittest.main()
