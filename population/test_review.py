from pathlib import Path
import sys
import unittest

from review import CASES, trial, run, BUILD, Memory
from storage_review import check, pack, unpack, WORKER, ACCOUNT

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class ReviewTests(unittest.TestCase):
    def test_paired_baseline(self):
        a = Memory(513,42,'pack4',32,build=ROOT)
        b = trial(513,42,32,'baseline',ROOT)
        for _ in range(32):
            self.assertEqual(a.step(),b.step())
        self.assertEqual(bytes(a.p.data),bytes(b.p.data))
        self.assertEqual(bytes(a.data),bytes(b.data))
        self.assertEqual(bytes(a.p.news),bytes(b.p.news))
        self.assertEqual(bytes(a.history),bytes(b.history))

    def test_variants(self):
        results = {}
        for case in CASES:
            results[case],heard = run(513,42,32,case,ROOT)
            self.assertEqual(len(heard),6*513)
        self.assertLess(results['inertia']['finish'],results['baseline']['finish'])
        self.assertGreater(results['forecast']['forced'],results['baseline']['forced'])
        self.assertGreater(results['pooling']['low'],results['baseline']['low'])
        self.assertGreater(results['decay']['reach'],results['baseline']['reach'])

    def test_roundtrip(self):
        t = trial(129,3,255,'baseline',ROOT)
        self.assertEqual(check(t),114)
        for day in range(1,256):
            t.step()
            if day in (7,9,10,255):
                self.assertGreater(check(t),114)
        t.validate()
        t.p.data[0] += 1
        with self.assertRaises(ValueError):
            check(t)

    def test_fail_closed(self):
        for widths in (WORKER,ACCOUNT,(8,24)):
            fields = [(1<<w)-1 for w in widths]
            self.assertEqual(unpack(pack(fields,widths),widths),fields)
            fields[-1] += 1
            with self.assertRaises(ValueError):
                pack(fields,widths)
        with self.assertRaises(ValueError):
            pack([0],(4,4))


if __name__=='__main__':
    unittest.main()
