import json
from pathlib import Path
import sys
import unittest

import ripple as r

BUILD = Path(sys.argv.pop(1)).resolve()


class RippleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        _, cls.record = r.generate(5, BUILD)

    def test_flow(self):
        model = r.bind(self.record, BUILD, 7)
        purse = r.Purse(model)
        with self.assertRaises(ValueError):
            purse.move(0, -100)
        with self.assertRaises(ValueError):
            purse.move(5, 1)
        purse.move(0, -40)
        model.step()
        purse.validate()
        with self.assertRaises(ValueError):
            model.validate()
        purse.move(5, 40)
        for _ in range(10):
            model.step()
        purse.validate()
        # Keep global money constant but attribute the income to a wrong home.
        purse.net[5] -= 1
        purse.net[9] += 1
        with self.assertRaises(ValueError):
            purse.validate()

    def test_missing_fee(self):
        # Discovered in seed 7. Offset only the first missed fee from the
        # visitor's purse before day two. No change to the victim or news.
        for loss, offset, first, second in [(0,0,3,3),(40,0,0,0),(40,2,0,3)]:
            t = r.bind(self.record,BUILD,7)
            purse = r.Purse(t)
            purse.move(87,-loss)
            provider = lambda i: t.visits[15*i+3*(3-1)+1]
            self.assertEqual((provider(87),provider(50)),(50,84))
            t.step()
            self.assertEqual(t.t.state[10*87+4],first)
            self.assertEqual(t.accounts[4*50],2 if first else 0)
            purse.move(50,offset)
            t.step()
            self.assertEqual(t.t.state[10*50+4],second)
            purse.validate()

    def test_replay(self):
        base = r.simulate(self.record, BUILD, 7, 'control')
        noop = r.simulate(self.record, BUILD, 7, 'control', base=base)
        self.assertEqual(noop['trace'], base['trace'])
        for sample in noop['metrics']:
            self.assertFalse(any(v for k,v in sample.items() if k!='day'))
        report = json.loads(r.OUTPUT.read_text())
        self.assertEqual(report['trial'], self.record['id'])
        self.assertEqual(sorted(row['home'] for row in report['rows']), list(range(1,28)))
        row = report['rows'][0]
        for case,expected in row['trials'].items():
            replay = r.simulate(self.record, BUILD, row['seed'], case, row['victim'], row['seller'], base=base)
            self.assertEqual(expected,{k:replay[k] for k in expected})
        for row in report['rows']:
            trials = row['trials']
            self.assertEqual(trials['export']['trace'],trials['large']['trace'])
            for case,t in trials.items():
                for m in t['metrics']:
                    amount = r.CASES[case]
                    self.assertEqual(m['held'],amount if m['day']==1 or case in ('large','small') else 0)
                    self.assertEqual(m['exported'],amount if m['day']>1 and case=='export' else 0)
                    self.assertLessEqual(m['today'],m['recent'])
                    self.assertLessEqual(m['recent'],m['ever'])


if __name__=='__main__':
    unittest.main()
