from pathlib import Path
import sys
import unittest

from integrated import BUILD, Integrated
from resilience import Economy

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class ResilienceTests(unittest.TestCase):
    def test_legacy_replay(self):
        for held in (1,3):
            a = Integrated(503,42,'reserve',held,ROOT)
            b = Economy(503,42,'reserve',held,ROOT)
            for _ in range(32):
                a.step()
                b.step()
                self.assertEqual(bytes(a.p.data),bytes(b.p.data))
                self.assertEqual(bytes(a.t.state),bytes(b.t.state))
                b.validate()

    def test_net_pay_including_delayed_week(self):
        t = Economy(103,42,'three',3,ROOT)
        history = []
        for day in range(1,30):
            t.step()
            history.append([a==2 for a in t.t.state[4::10]])
            t.validate()
            for i in range(t.p.n):
                work,wage,earned,paid = t.p.data[16*i+1:16*i+5]
                cutoff = day//7*7
                if 7<=day<10 and work<t.p.affected:
                    cutoff = 0
                self.assertEqual(earned,wage*(day-sum(h[i] for h in history[:-1])))
                self.assertEqual(paid,wage*(cutoff-sum(h[i] for h in history[:max(0,cutoff-1)])))
        self.assertGreater(t.assigned,0)
        self.assertGreater(t.fees,0)
        t.accounts[0] += 1
        with self.assertRaises(ValueError):
            t.validate()

    def test_notice_boundary(self):
        a,b = [Economy(1003,0,m,1,ROOT) for m in ('late','three')]
        for day in range(1,15):
            x,y = a.step(),b.step()
            if day<4:
                self.assertEqual(x,y)
            self.assertEqual(y['notices']>0,4<=day<=6)
            self.assertEqual(a.p.summary()['informed'],b.p.summary()['informed'])
            self.assertEqual(bytes(a.p.news),bytes(b.p.news))
        a.validate()
        b.validate()

    def test_layouts(self):
        a,b = [Economy(503,4,'three',3,ROOT,w) for w in (0,1)]
        for _ in range(42):
            self.assertEqual(a.step(),b.step())
            self.assertEqual(bytes(a.accounts),bytes(b.accounts))
            self.assertEqual(bytes(a.t.state),bytes(b.t.state))
        a.validate()
        b.validate()


if __name__=='__main__':
    unittest.main()
