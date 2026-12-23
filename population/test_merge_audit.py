import json
from pathlib import Path
import sys
import unittest

import merge_audit as audit
import merge_boundary as boundary
import storage_review

BUILD=Path(sys.argv.pop(1)) if len(sys.argv)>1 else audit.f.BUILD


class Audit(unittest.TestCase):
    def test_timing_replay(self):
        saved=json.loads((audit.ROOT/'merge_scale.json').read_text())
        self.assertEqual([r['n'] for r in saved],list(audit.SIZES))
        for row in saved:
            self.assertEqual(row['buffers']['live'],260*row['n'])
            self.assertEqual(row['buffers']['history'],5*row['days']*row['n'])
            self.assertEqual(len(row['rows']),audit.DAYS)
        self.assertEqual(audit.run(1000,audit.DAYS,BUILD)['digest'],saved[0]['digest'])

    def test_legacy(self):
        row=audit.run(1000,audit.DAYS,BUILD,legacy=True)
        self.assertEqual(row['buffers']['live'],196000)
        t=audit.setup(85,2,BUILD)
        with self.assertRaisesRegex(ValueError,'household assignment changed'):
            storage_review.check(t)

    def test_boundary(self):
        saved=json.loads((audit.ROOT/'merge_boundary.json').read_text())
        for wide in (0,1):
            result=boundary.experiment(BUILD,wide)
            self.assertEqual(result,saved)
            self.assertEqual((result['within'],result['across'],result['seventh']),(2,0,0))
            self.assertGreater(result['ambiguous']['wrong_place'],0)
            self.assertEqual(result['scoped']['wrong_place'],0)
            self.assertGreater(result['changed_reports'],0)

    def test_partial_block(self):
        # Uneven households, partial blocks, both resident encodings.
        for n in (85,128,129,255,257):
            outcomes=[]
            for wide in (0,1):
                t=audit.setup(n,14,BUILD,wide)
                daily=[]
                for day in range(14):
                    daily.append(t.step())
                    for i,peer in enumerate(t.meetings[day*n:(day+1)*n]):
                        if peer:
                            j=i//128*128+peer-1
                            self.assertLess(j,n)
                            labels=[t.visits[15*u+3*t.actions[u]-1] for u in (i,j)]
                            self.assertEqual(labels[0],labels[1])
                            self.assertGreater(labels[0],0)
                t.validate()
                outcomes.append((daily,bytes(t.meetings),bytes(t.history),bytes(t.p.news)))
            self.assertEqual(*outcomes)


if __name__=='__main__':
    unittest.main()
