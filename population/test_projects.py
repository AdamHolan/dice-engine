from pathlib import Path
import sys
import unittest

from dynamics import Trial
from preferences import BUILD, Experiment
from projects import Projects, run

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class ProjectTests(unittest.TestCase):
    def test_replay_light_inertia(self):
        e = Experiment(1000,42,ROOT)
        a,b = Trial(e,False,3),Projects(e,'control')
        for _ in range(32):
            x,y = a.step(),b.step()
            self.assertEqual((x[0],x[6],sum(x[7:11])),(y['rest'],y['switch'],4*y['gap']))
            self.assertEqual(a.state[4::5],b.state[4::10])

    def scholar(self,case,focus,**options):
        e = Experiment(5,42,ROOT,wide=1)
        e.pop.data[22:29] = [15,0,0,0,15,0,15]
        e.pop.data[15] = 0
        t = Projects(e,case,**options)
        t.state[:10] = [0,0,0,0,0,0,0,0,focus,0]
        t.state[10:] = [15,15,15,15,0,0,0,0,0,0]*4
        return t

    def test_timing_and_budget_priority(self):
        for held in range(4):
            t = self.scholar('forecast',9,held=held,extend=True)
            t.step()
            self.assertEqual(t.state[0],4-held)
            self.assertEqual(t.clone().step(8)['forced'],1)
            t.step()
            self.assertEqual(t.step()['finish'],1)
            self.assertEqual(t.state[0],10)
        with self.assertRaises(ValueError):
            self.scholar('forecast',9,held=5)

    def test_delayed_layouts(self):
        from delay import measure
        for anticipate in (True,False):
            a,b = [measure(Experiment(500,42,ROOT,wide=i),'forecast',3,True,anticipate)
                   for i in (0,1)]
            self.assertEqual(a,b)
            self.assertGreater(a['archive_finishes'],0)

    def test_affordability(self):
        a,b = self.scholar('daily',5),self.scholar('forecast',5)
        self.assertEqual(a.step()['start'],1)
        self.assertEqual(b.step()['rest'],5)
        self.assertEqual(a.step()['forced'],1)
        self.assertEqual((a.state[4],a.state[6]),(5,1))  # Starts gardening instead.

    def test_exact_budget_completion_and_shock(self):
        t = self.scholar('forecast',9)
        t.step()
        self.assertEqual(t.state[:10], [3,1,0,0,1,2,1,2,6,0])
        shocked = t.clone()
        self.assertEqual(shocked.step(8)['forced'],1)
        self.assertEqual(t.state[6],1)
        t.step()
        self.assertEqual(t.step()['finish'],1)
        self.assertEqual(t.state[0],10)
        self.assertEqual(t.state[6:10], [0,6,0,0])
        with self.assertRaises(ValueError):
            t.step(-1)

    def test_replay_and_accounting(self):
        a,b = [Experiment(2000,1,ROOT,wide=i) for i in (0,1)]
        for case in ('daily','forecast','scarcity'):
            x,y = Projects(a,case),Projects(b,case)
            for day in range(32):
                bill = 8 if day==10 else 0
                self.assertEqual(x.step(bill),y.step(bill))
                self.assertEqual(bytes(x.state),bytes(y.state))
                self.assertLessEqual(max(x.state),15)
            if case!='daily':
                self.assertEqual(run(a,case)['forced_pct'],0)


if __name__=='__main__':
    unittest.main()
