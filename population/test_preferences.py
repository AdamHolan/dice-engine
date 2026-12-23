from pathlib import Path
import sys
import unittest

from dynamics import Trial
from preferences import (BASE, BUILD, EXTRA, FIT, GAP, ROUTINE, VALUES,
                         Experiment, action, compare_news)

ROOT = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else BUILD


class Preferences(unittest.TestCase):
    def setUp(self):
        self.e = Experiment(2000,42,ROOT,wide=1)
        self.s = self.e.start()

    def test_equal_rates_replay_fit(self):
        t = Trial(self.e)
        for loss in [0,0,6,0,0,0]:
            a = self.e.step(self.s,FIT,loss)
            b = t.step(loss)
            self.assertEqual(b[:7], [*a['choices'].values(),a['switches']])
            self.assertEqual(b[7:11], [4*g for g in a['gaps'].values()])
            self.assertEqual(t.state[4::5],self.s[4::5])

    def test_quarter_rates_and_interrupt(self):
        t = Trial(self.e,True,6)
        self.e.pop.data[22:26] = [0,15,0,0]
        self.e.pop.data[15] = 15
        t.state[:5] = [60,60,60,60,4]
        t.history[:2] = [3,2]
        t.step(6)
        self.assertEqual(t.state[:5],[60,39,56,58,3])
        self.assertEqual(t.history[:2],[4,2])
        t.step()
        self.assertEqual(t.history[1],1)
        t.step()
        self.assertEqual(t.history[1],0)
        with self.assertRaises(ValueError):
            t.step(-1)

    def test_dynamics_layouts(self):
        a = Trial(self.e,True,3)
        b = Trial(Experiment(2000,42,ROOT),True,3)
        for loss in [0,0,0,6,0,0]:
            self.assertEqual(a.step(loss),b.step(loss))
        self.assertEqual(bytes(a.state),bytes(b.state))
        self.assertEqual(bytes(a.history),bytes(b.history))

    def test_matched_motives(self):
        # Two residents want only knowledge. Match all except temperament.
        for i, (patience, social, risk, precision) in enumerate([(14,1,0,15),(0,15,15,0)]):
            row = i*30+14
            for j,x in enumerate((15,0,0,0)):
                self.e.pop.data[row+8+j] = x
            for j,x in zip((12,1,13,14),(patience,social,risk,precision)):
                self.e.pop.data[row+j] = x
            self.s[i*5:i*5+5] = [0]*5
        self.assertEqual(self.e.scores(self.s,0,GAP), self.e.scores(self.s,1,GAP))
        self.e.step(self.s,FIT)
        self.assertEqual((self.s[4],self.s[9]), (1,2))
        self.assertEqual(self.s[:4],self.s[5:9])

    def test_intervals_and_costs(self):
        menu = {'study': action((5,0,0,0), patience=(10,15))}
        self.s[:4] = [0]*4
        self.e.pop.data[22] = 15
        scores = []
        for patience in (3,10,15):
            self.e.pop.data[26] = patience
            self.e.pop.data[27] = 15-patience
            scores.append(self.e.scores(self.s,0,FIT,menu)['study'])
        self.assertLess(scores[0],scores[1])
        self.assertEqual(scores[1],scores[2])
        self.s[0] = 15
        self.e.step(self.s,FIT,menu=menu)
        self.assertEqual(self.s[4],1)  # one point faded, five reward exceeds four cost
        self.s[0] = 15
        self.e.step(self.s,FIT,menu={'study':action((4,0,0,0))})
        self.assertEqual(self.s[4],0)  # no benefit after costs

    def test_shock_and_recovery(self):
        self.assertFalse(any(self.e.run(VALUES)['lecture_delta']))
        for policy in (GAP,FIT,ROUTINE):
            r = self.e.run(policy)
            self.assertGreater(r['lecture_delta'][0],0)
            d = r['recognition_gap_delta']
            self.assertLess(abs(d[-1]), d[0])
            self.assertGreater(r['novel'],0)
        self.assertLess(self.e.run(ROUTINE)['switch_pct'], self.e.run(FIT)['switch_pct'])

    def test_replay_layout_and_holdout(self):
        packed = Experiment(2000,42,ROOT)
        original = packed.pop.digest()
        for policy in (VALUES,GAP,FIT,ROUTINE):
            a = packed.run(policy)
            b = self.e.run(policy)
            for r in (a,b):
                del r['day_ms']
            self.assertEqual(a,b)
            self.assertEqual(packed.run(policy)['digest'],a['digest'])
        self.assertEqual(original,packed.pop.digest())
        s = packed.start()
        result = packed.step(s,FIT,menu=BASE|EXTRA)
        self.assertEqual(sum(result['choices'].values()),packed.n)
        self.assertLessEqual(max(s),15)

    def test_news_and_bounds(self):
        r = compare_news(1000,42,ROOT)
        for k,v in r['e5'].items():
            self.assertEqual(v['initial'],r['projected'][k]['initial'])
        self.assertNotEqual(r['e5'],r['projected'])
        self.assertTrue(all(0 < n <= 1000 for n in r["changed_listeners"].values()))
        with self.assertRaises(ValueError):
            action((5,0,0,0),patience=(12,4))
        with self.assertRaises(ValueError):
            self.e.step(self.s,FIT,loss=16)


if __name__ == '__main__':
    unittest.main()
