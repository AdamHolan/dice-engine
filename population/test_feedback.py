from pathlib import Path
import sys
import unittest

from encounters import links, FIT_DAYS, TEST_DAYS
from feedback import Feedback, MODES, BUILD
from resilience import Economy

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class LiveTests(unittest.TestCase):
    def test_fixed_replay(self):
        a,b = Feedback(517,42,'fixed',build=ROOT),Economy(517,42,'late',build=ROOT)
        for _ in range(32):
            self.assertEqual(a.step(),b.step())
            self.assertEqual(bytes(a.p.data),bytes(b.p.data))
        a.validate()
        with self.assertRaises(ValueError):
            a.step()
        with self.assertRaises(ValueError):
            Feedback(517,42,'recent',days=256,build=ROOT)

    def test_chronology_and_no_feedback(self):
        n = 513
        trials = [Feedback(n,42,m,3,FIT_DAYS+TEST_DAYS,False,ROOT,stable=False) for m in MODES]
        for day in range(FIT_DAYS+TEST_DAYS):
            for t in trials:
                before = t.p.data[9::16]
                t.step()
                if t.mode:
                    self.assertEqual(t.history[day*n:(day+1)*n],before)
                self.assertEqual(bytes(t.t.state),bytes(trials[0].t.state))
                self.assertEqual(bytes(t.accounts),bytes(trials[0].accounts))
        for mode,t in zip(MODES,trials):
            t.validate()
            if t.mode:
                self.assertEqual(t.history[32*n:33*n],links(t.p,t.actions,mode)[::3])

    def test_historical_source(self):
        t = Feedback(2000,4,'recent',build=ROOT)
        for _ in range(32):
            t.step()
        t.validate()
        for i in range(t.p.n):
            day,src = t.p.data[16*i+12:16*i+14]
            if day and src!=i+1 and t.history[(day-1)*t.p.n+src-1]==i:
                t.history[(day-1)*t.p.n+src-1] = src-1
                with self.assertRaises(ValueError):
                    t.validate()
                return
        self.fail('expected a local payroll relay')

    def test_absence_cannot_reshuffle_another_activity(self):
        a,b = [Feedback(128,42,'recent',days=1,build=ROOT) for _ in range(2)]
        for trial in (a,b):
            trial.t.state[4::10] = [1]*64+[2]*64
        b.t.state[4] = 0
        for trial in (a,b):
            trial.update(trial.p.data,trial.t.state,128,42,1,trial.mode|trial.order,
                         trial.actions,trial.prior,None,trial.history)
        self.assertTrue(any(a.prior[64:]))
        self.assertEqual(a.prior[64:],b.prior[64:])

    def test_live_no_response(self):
        trials = [Feedback(503,4,m,1,32,False,ROOT) for m in MODES]
        for t in trials:
            for _ in range(32):
                t.step()
            t.validate()
            self.assertEqual(bytes(t.actions),bytes(trials[0].actions))
            self.assertEqual(t.p.data[6::16],trials[0].p.data[6::16])
        self.assertNotEqual(bytes(trials[0].p.news),bytes(trials[-1].p.news))

    def test_layouts(self):
        a,b = [Feedback(503,42,'familiar',3,32,True,ROOT,w) for w in (0,1)]
        for _ in range(32):
            self.assertEqual(a.step(),b.step())
        for key in ('actions','history','counts'):
            self.assertEqual(bytes(getattr(a,key)),bytes(getattr(b,key)))
        self.assertEqual(bytes(a.p.news),bytes(b.p.news))
        a.validate()
        b.validate()


if __name__=='__main__':
    unittest.main()
