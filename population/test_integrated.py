from pathlib import Path
import sys
import unittest

from integrated import BUILD, Integrated, MODES
from projects import TERMS

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class IntegrationTests(unittest.TestCase):
    def test_books_and_provenance(self):
        for mode in MODES:
            t = Integrated(1003,42,mode,1,ROOT)
            p = t.p
            balance = sum(p.data[6::16])
            for _ in range(32):
                d = t.step()
                p.validate()
                self.assertEqual(sum(p.data[6::16])+sum(p.data[5::16]),
                                 balance+sum(p.data[4::16]))
                if mode!='separate':
                    self.assertEqual(d['paid'],sum(TERMS[a-1][-1] for a in t.t.state[4::10] if a))
                    self.assertLessEqual(max(t.t.state),15)

    def test_warning_timing_and_news_independence(self):
        a,b = [Integrated(2000,42,m,3,ROOT) for m in ('reserve','warning')]
        changed = False
        for day in range(1,33):
            x,y = a.step(),b.step()
            self.assertEqual(y['warned'],b.p.summary()['informed'] if 7<=day<=9 else 0)
            if day<7:
                self.assertEqual(bytes(a.t.state),bytes(b.t.state))
            changed |= x['paid']!=y['paid']
        self.assertTrue(changed)
        self.assertEqual(bytes(a.p.news),bytes(b.p.news))
        self.assertEqual(a.p.topic_counts(),b.p.topic_counts())

    def test_layout_replay(self):
        for held in (1,3):
            a,b = [Integrated(503,4,'warning',held,ROOT,w) for w in (0,1)]
            for _ in range(32):
                x,y = a.step(),b.step()
                for k in x.keys()-{'economy','news','choices'}:
                    self.assertEqual(x[k],y[k])
                self.assertEqual(bytes(a.t.state),bytes(b.t.state))
            self.assertEqual(a.p.summary(),b.p.summary())


if __name__=='__main__':
    unittest.main()
