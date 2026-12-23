"""C8. Check choice histories against a scalar reference and C7."""
import json
from random import Random
import sys
import unittest

import forgetting as fg

f=fg.f
BUILD=f.Path(sys.argv.pop(1)) if len(sys.argv)>1 else f.BUILD
DATA=json.loads((f.ROOT/'forgetting.json').read_text())


class Forgetting(unittest.TestCase):
    def setUp(self):
        self.lib=fg.c.CDLL(str(BUILD/'population.so'))

    def test_scalar(self):
        rng=Random(35)
        for mode,period in enumerate([0,60,30]):
            n=128
            trace=bytes(rng.choice([0,1+(i+rng.randint(1,127))%n]) for i in range(n*180))
            choices,required=fg.replay(self.lib,n,trace,mode)
            for i in range(n):
                counts=[0]*(n+1)
                best=0
                for day in range(1,181):
                    k=(day-1)*n+i
                    peer=trace[k]
                    if period and (day+i)%period==0:
                        counts=[max(v-1,0) for v in counts]
                        if not counts[best]:
                            best=0
                    rival=best
                    if peer:
                        counts[peer]=min(15,counts[peer]+1)
                        if counts[peer]>=counts[best]:
                            best=peer
                    self.assertEqual(choices[k],best)
                    self.assertEqual(required[k],best!=rival and counts[rival]>1)

    def test_forgetting_and_reunion(self):
        def run(seq,mode):
            trace=bytes(v for peer in seq for v in (peer,0,0))
            a,b=fg.replay(self.lib,3,trace,mode)
            return a[::3],b[::3]
        for mode in range(6):
            a,b=run([2,2,3,3]+[0]*31+[2],mode)
            self.assertEqual(a[3],3)
            self.assertEqual(a[-1],2)
            self.assertEqual(b[-1],mode in (0,1,3))
            self.assertEqual(run([2]+[0]*70,mode)[0][-1],2 if mode in (0,3) else 0)
        self.assertEqual(run([2]*5+[0]*90,2)[0][-1],2)
        self.assertEqual(fg.reunions(bytes([2]+[0]*29+[2]+[0]*30+[2]),1),[61])

    def test_invalid(self):
        for mode,n,trace in [(6,2,b'00'),(0,2,b'\x01\x00'),(1,2,b'\x03\x00'),
                             (1,2,b'\x00'),(2,129,bytes(129)),(3,1,bytes(256))]:
            with self.assertRaises(ValueError):
                fg.replay(self.lib,n,trace,mode)

    def test_replay(self):
        result,inputs,lib=fg.experiment(BUILD)
        self.assertEqual(json.loads(json.dumps(result)),{k:v for k,v in DATA.items() if k!='ns'})
        for trial in result['trials']:
            for model in trial['results']:
                for k in fg.r.ARMS:
                    self.assertEqual(model[k]['rows'][0],model['open']['rows'][0])
                self.assertEqual(model['temporary']['rows'][1],model['closed']['rows'][1])
                temp=model['temporary']
                self.assertLessEqual(temp['required'],temp['revived'])
                self.assertLessEqual(temp['revived']+temp['already'],temp['opportunities'])
        # Timed path bypasses diagnostics and must return identical choices.
        n,trace=inputs[0]
        for mode in range(len(fg.POLICIES)):
            expected,_=fg.replay(lib,n,trace,mode)
            out=(fg.Byte*len(trace))()
            self.assertTrue(fg.kernel(lib)(mode,n,180,trace,(fg.Byte*(64*n))(),out,None))
            self.assertEqual(expected,bytes(out))


if __name__=='__main__':
    unittest.main()
