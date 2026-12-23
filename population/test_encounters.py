from pathlib import Path
import sys
import unittest

from encounters import BUILD, MODES, history, links, probe

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class Encounters(unittest.TestCase):
    def test_frequency_recency_and_holdout(self):
        p,trace = history(128,42,1,ROOT)
        trace[:] = bytes(len(trace))
        # Two eligible peers for resident zero. Guarantee a single pair per day.
        x,y = [i for i in range(4,128) if i not in p.data[10:12]][:2]
        for day,j in enumerate((x,x,y)):
            trace[day*128] = trace[day*128+j] = 1
        self.assertEqual(links(p,trace,'remember')[:3],[y,1,3])
        self.assertEqual(links(p,trace,'familiar')[:3],[x,2,3])
        trace[32*128:] = bytes([3])*(14*128)
        self.assertEqual(links(p,trace,'familiar')[:3],[x,2,3])
        trace[3*128] = trace[3*128+y] = 2
        self.assertEqual(links(p,trace,'familiar')[:3],[y,2,4])

    def test_replay_no_trace_mutation(self):
        p,trace = history(513,4,3,ROOT)
        original = bytes(trace)
        fixed = links(p,trace,'fixed')[::3]
        self.assertEqual(fixed,p.data[9::16])
        self.assertEqual(links(p,trace,'recent')[::3],links(p,trace,'remember')[::3])
        for mode in MODES:
            out = links(p,trace,mode)
            for i,j in enumerate(out[::3]):
                if out[3*i+2]:
                    self.assertEqual(i//128,j//128)
                    self.assertNotEqual(i//4,j//4)
                else:
                    self.assertEqual(j,fixed[i])
            probe(513,4,out[::3],ROOT)
        self.assertEqual(original,bytes(trace))

    def test_layouts(self):
        a,b = [history(503,42,1,ROOT,w) for w in (0,1)]
        self.assertEqual(bytes(a[1]),bytes(b[1]))
        for mode in MODES:
            self.assertEqual(bytes(links(*a,mode)),bytes(links(*b,mode)))


if __name__=='__main__':
    unittest.main()
