from pathlib import Path
import sys
import unittest

from compact import BUILD, Memory, WIDTH, audit
from feedback import Feedback

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class MemoryTests(unittest.TestCase):
    def test_matrix_is_live_control(self):
        a = Feedback(513,42,'familiar',days=90,build=ROOT)
        b = Memory(513,42,'matrix',90,build=ROOT)
        for _ in range(90):
            self.assertEqual(a.step(),b.step())
            self.assertEqual(bytes(a.p.data),bytes(b.p.data))
        self.assertEqual(bytes(a.counts),bytes(b.data))
        self.assertEqual(audit(b)['agreement'],100)
        b.validate()

    def test_layouts_and_closure(self):
        for model in WIDTH:
            a,b = [Memory(259,42,model,60,True,ROOT,w) for w in (0,1)]
            for day in range(60):
                self.assertEqual(a.step(),b.step())
                if day>=30:
                    self.assertFalse(any(x==4 and y for x,y in zip(a.actions,a.cohort)))
            self.assertEqual(bytes(a.data),bytes(b.data))
            self.assertEqual(bytes(a.history),bytes(b.history))
            a.validate()
            b.validate()

    def test_packed_fields_saturate(self):
        for bits in (2,3,4):
            t = Memory(128,42,'pack'+str(bits),255,build=ROOT)
            # Force repeated meetings at several offsets including straddling
            # fields and the last byte. Avoid the two pre-existing contacts.
            peers = [i for i in (4,5,6,7,10,13,18,21,127) if i not in t.p.data[10:12]]
            expected = 0
            for peer in peers:
                t.t.state[4::10] = [0]*128
                t.t.state[4] = t.t.state[10*peer+4] = 1
                for day in range(1,20):
                    t.update(t.p.data,t.t.state,128,42,day,t.mode,t.actions,
                             t.meetings,t.data,t.history)
                expected |= ((1<<bits)-1)<<(peer*bits)
                self.assertEqual(int.from_bytes(bytes(t.data[:bits*16]),'little'),expected)

    def test_admission_promotion_and_decay(self):
        for model,short in [('A',0),('B',0),('C',4),('D',2)]:
            t = Memory(128,4,model,build=ROOT)
            peers = [i for i in range(4,20) if i not in t.p.data[10:12]]
            def meet(day,peer):
                t.t.state[4::10] = [0]*128
                if peer:
                    t.t.state[4] = t.t.state[10*peer+4] = 1
                t.update(t.p.data,t.t.state,128,4,day,t.mode,t.actions,
                         t.meetings,t.data,t.history)
            if short:
                meet(1,peers[0])
                meet(2,peers[0])
                self.assertEqual(t.data[2*short:2*short+2],[peers[0]+1,2])
                meet(3,peers[1])
                meet(7,None)
                self.assertEqual(t.data[:2],[0,0])
                meet(30,None)
                self.assertEqual(t.data[2*short+1],1)
            else:
                for day,peer in enumerate(peers[:9],1):
                    meet(day,peer)
                if model=='A':
                    self.assertEqual(t.data[:16],[0]*16)
                else:
                    self.assertEqual(t.data[:2],[peers[8]+1,1])
                    self.assertNotIn(peers[0]+1,t.data[:16:2])
                    meet(30,None)
                    self.assertEqual(t.data[:16],[0]*16)


if __name__=='__main__':
    unittest.main()
