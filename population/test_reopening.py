"""C7 replay, control alignment and familiarity sensitivity."""
import json
import sys
import unittest

import reopening as r

f=r.f
BUILD=f.Path(sys.argv.pop(1)) if len(sys.argv)>1 else f.BUILD
DATA=json.loads((f.ROOT/'reopening.json').read_text())


class ReopeningTests(unittest.TestCase):
    def test_replay(self):
        self.assertEqual(DATA,r.experiment(BUILD))

    def test_controls(self):
        self.assertEqual(len(DATA),8)
        for d in DATA:
            self.assertEqual([t['seed'] for t in d['trials']],list(r.c6.s.TEST))
            for trial in d['trials']:
                self.assertEqual([a['day'] for a in trial['rows']],list(r.CHECKS))
                first=trial['rows'][0]
                self.assertEqual(first['open'],first['temporary'])
                for row in trial['rows']:
                    self.assertEqual(row['open']['different'],0)
                    if row['day']<r.REOPEN:
                        self.assertEqual(row['temporary'],row['closed'])
                    for k in r.ARMS:
                        a=row[k]
                        self.assertLessEqual(a['continuous'],a['original'])
                        self.assertLessEqual(a['original'],first[k]['learned'])
                        self.assertLessEqual(a['bridges'],a['learned'])
                        self.assertLessEqual(a['cross'],a['reach'])
                        self.assertLessEqual(a.get('returned',0)+a['continuous'],a['original'])
                        self.assertLessEqual(a.get('gained',0),a['bridges'])
                for k in r.ARMS:
                    seq=[row[k]['continuous'] for row in trial['rows']]
                    self.assertEqual(seq,sorted(seq,reverse=True))

    def test_no_split_and_wide(self):
        rec=f.load()[0]
        run=rec['runs'][0]
        case=json.loads((f.ROOT/'supper_links.json').read_text())[0]['shared']
        case['users']=[]
        baseline=case['rows'][0].copy()
        baseline['mixedSplit']=baseline['mixedPool']
        result=r.simulate(rec,run,case,baseline,BUILD)
        self.assertEqual(result,r.simulate(rec,run,case,baseline,BUILD,1))
        for row in result['rows']:
            self.assertEqual(row['open'],row['temporary'])
            self.assertEqual(row['open'],row['closed'])

    def test_counter_width(self):
        full=r.experiment(BUILD,'matrix')
        for a,b in zip(DATA,full,strict=True):
            for t,u in zip(a['trials'],b['trials'],strict=True):
                self.assertEqual(t['trace'],u['trace'])
                for p,q in zip(t['rows'],u['rows'],strict=True):
                    if all(p[k]['saturated']==0 for k in r.ARMS):
                        self.assertEqual(p,q)
        def totals(report,key):
            return [sum(t['rows'][-1][k][key] for d in report for t in d['trials']) for k in r.ARMS]
        self.assertEqual(totals(full,'cross'),totals(DATA,'cross'))
        self.assertEqual(totals(full,'different'),[0,849,1664])
        self.assertEqual(totals(DATA,'different'),[0,847,1662])


if __name__=='__main__':
    unittest.main()
