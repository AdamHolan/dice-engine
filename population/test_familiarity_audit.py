import json
from pathlib import Path
from random import Random
import sys
import unittest

import familiarity_audit as audit

BUILD=Path(sys.argv.pop(1)) if len(sys.argv)>1 else audit.f.BUILD


class Adaptive(unittest.TestCase):
    def setUp(self):
        self.lib=audit.c.CDLL(str(BUILD/'population.so'))
        self.fn=audit.kernel(BUILD)

    def compare(self,n,trace):
        for policy in (0,1):
            expected=audit.reference(self.lib,n,trace,policy)
            for slots in audit.SLOTS:
                choices,counts,stats=audit.adaptive(self.fn,n,trace,policy,slots)
                self.assertEqual((choices,counts),expected)
                self.assertEqual(stats[2],sum(map(bool,counts)))

    def test_partial_rows(self):
        rng=Random(12)
        for n in (1,2,3,4,5,42,43,85,127,128):
            self.compare(n,bytes(0 if n==1 or rng.random()<.15 else
                             (i+rng.randrange(1,n))%n+1 for i in range(n*255)))

    def test_overflow(self):
        n=128
        trace=bytes((i+1+(day//16)%10)%n+1 for day in range(255) for i in range(n))
        self.compare(n,trace)
        _,scores,stats=audit.adaptive(self.fn,n,trace,0,2)
        self.assertEqual(stats[1],128)
        self.assertEqual(max(scores),15)

    def test_invalid(self):
        for n,t in [(3,b'abc'),(2,b'\x01\x00'),(129,bytes(129)),(5,b'')]:
            with self.assertRaises(ValueError):
                audit.adaptive(self.fn,n,t,0,2)

    def test_saved(self):
        report=json.loads((audit.f.ROOT/'familiarity_audit.json').read_text())
        groups,_=audit.audit(BUILD)
        self.assertEqual(groups,report['groups'])


if __name__=='__main__':
    unittest.main()
