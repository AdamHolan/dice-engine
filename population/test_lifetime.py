"""Cross-check the lifetime kernel with the earlier Python memory rule."""
import json
from pathlib import Path
import sys
import unittest

import lifetime as study

BUILD=Path(sys.argv.pop(1)) if len(sys.argv)>1 else study.l.audit.f.BUILD


class LifetimeTests(unittest.TestCase):
    def test_old_fixture(self):
        n=256
        trace,locations,days=study.stream(BUILD,False,1,n)
        movers,rows=study.l.generate(BUILD,blocks=2,days=360)
        expected=study.l.experiment(movers,rows,'three')['snapshots'][2]
        self.assertEqual(list(trace),[v for row in rows for v in row])
        result=study.replay(BUILD,n,1,trace,locations,days)['permanent'][0]
        for new,old in [('records','lasting'),('active','active'),('dormant','dormant')]:
            self.assertEqual(result[new],expected[old])

    def test_annual(self):
        n=256
        years=7
        events,loc,when=study.stream(BUILD,True,years,n)
        results=study.replay(BUILD,n,years,events,loc,when)
        m=study.l.Memory(n,'three')
        switches=0
        positions=dict(zip(when,range(len(when))))
        for d in range(1,years*360+1):
            if d in positions:
                offset=positions[d]*n
                m.move(loc[offset:offset+n])
            for i,j in enumerate(events[(d-1)*n:d*n]):
                change=m.update(d,i,j)
                if change:
                    switches+=change[3]
            if d%360==0:
                row=results['permanent'][d//360-1]
                self.assertEqual(sum(map(len,m.known)),row['records'])
                self.assertEqual(switches,row['decisions'])
                self.assertEqual(sum(map(len,m.score)),row['active'])
                switches=0
        for mode,rows in results.items():
            for j,row in enumerate(rows):
                self.assertEqual(row['matches']+row['missed'],results['permanent'][j]['decisions'])
                if mode.startswith('cap'):
                    self.assertLessEqual(row['dormant'],int(mode[3:])*n)
                if mode=='current':
                    self.assertEqual(row['dormant'],0)
                if mode=='five_years' and j<5:
                    self.assertEqual(row['same'],n*360)

    def test_reunion(self):
        # Peer 1 goes dormant, then displaces peer 2 on a two-point tie.
        n=3
        events=study.array('h',[-1]*(360*n))
        for day in [1,2,3,205]:
            events[(day-1)*n]=1
        for day in [203,204]:
            events[(day-1)*n]=2
        loc=study.array('H',range(n))
        dates=study.array('I',[1])
        trial=study.replay(BUILD,n,1,events,loc,dates)
        self.assertEqual(trial['permanent'][0]['decisions'],1)
        self.assertEqual(trial['current'][0]['decisions'],0)
        sample=study.ablations(BUILD,events,loc,dates,[0],n,1)[0]
        self.assertEqual((sample['records'],sample['unchanged']),(1,0))
        events[0]=0
        with self.assertRaises(ValueError):
            study.replay(BUILD,n,1,events,loc,dates)

    def test_saved(self):
        data=json.loads((study.ROOT/'lifetime.json').read_text())
        original=json.loads((study.ROOT/'lasting.json').read_text())['cases']['three']['snapshots']
        for d in data.values():
            series=d['series']
            self.assertEqual(len(d['sample']),64)
            self.assertEqual(len(series['permanent']),80)
            for row in original[2:]:
                self.assertEqual(row['lasting'],data['settled']['series']['permanent'][row['day']//360-1]['records'])
            self.assertEqual(series['permanent'][0]['records'],original[2]['lasting'])
            for row in d['sample']:
                self.assertLessEqual(row['early_unchanged'],row['unchanged'])
                self.assertLessEqual(row['unchanged']+row['late'],row['records'])


if __name__=='__main__':
    unittest.main()
