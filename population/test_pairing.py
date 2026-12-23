from pathlib import Path
import sys
import unittest

from compact import BUILD, Memory
from pairing import absences

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class PairingTests(unittest.TestCase):
    def test_single_absence_bound(self):
        t = Memory(128,42,'matrix',build=ROOT)
        t.step()
        full = [1]*128
        self.assertGreater(max(absences(t,False,full)),7)
        for day in range(1,17):
            t.p.day = day
            for n in (7,31,65,127,128):
                for labels in (full[:n],[i%6 for i in range(n)]):
                    self.assertLessEqual(max(absences(t,True,labels)),(n-1).bit_length())

    def test_maximal_pairs_before_eligibility(self):
        # Give each resident their own home and exclude no other local peers.
        # This fixture exercises matching alone without a simulated day.
        n = 253
        t = Memory(n,3,'matrix',build=ROOT)
        for field in (0,10,11):
            t.p.data[field::16] = list(range(n))
        for labels in ([1]*n, [i%6 for i in range(n)], [0]*n):
            t.t.state[4::10] = labels
            t.update(t.p.data,t.t.state,n,3,1,t.mode|t.pairing,
                     t.actions,t.meetings,t.data,t.history)
            for base in (0,128):
                group = labels[base:base+128]
                seen = t.meetings[base:base+128]
                self.assertEqual(sum(bool(x) for x in seen),
                                 sum(group.count(k)//2*2 for k in range(1,6)))
                for i,j in enumerate(seen):
                    if j:
                        self.assertNotEqual(i+1,j)
                        self.assertTrue(group[i])
                        self.assertEqual(group[i],group[j-1])
                        self.assertEqual(seen[j-1],i+1)

    def test_packed_and_full_same_live_meetings(self):
        a,b = [Memory(512,42,m,32,build=ROOT) for m in ('matrix','pack4')]
        for _ in range(32):
            self.assertEqual(a.step(),b.step())
        self.assertEqual(bytes(a.meetings),bytes(b.meetings))
        self.assertEqual(bytes(a.history),bytes(b.history))
        a.validate()
        b.validate()


if __name__=='__main__':
    unittest.main()
