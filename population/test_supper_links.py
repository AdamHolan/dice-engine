"""C6 checks on archived trials and fresh native replays."""
import contextlib
import io
import json
import sys
import unittest

import supper_links as study

f=study.f
BUILD=f.Path(sys.argv.pop(1)) if len(sys.argv)>1 else f.BUILD
DATA=json.loads((f.ROOT/'supper_links.json').read_text())


class Links(unittest.TestCase):
    def test_replay(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(json.loads(json.dumps(study.experiment(BUILD))),DATA)

    def test_site_rule(self):
        for i,(rec,src) in enumerate(zip(f.load(),[*study.s.terrain.subsistence.SURVEYS,None],strict=True)):
            world=study.s.terrain.woods(src) if src else study.s.terrain.generic()
            for j,run in enumerate(rec['runs']):
                d=DATA[i*2+j]
                times,sites=study.s.network(world,run)
                common=world['common']
                allowed=[p for p in sites if sum(t[p]<t[common] for t in times.values())>=2]
                def cost(site):
                    return sum(d['sizes'][str(h)]*min(t[site],t[common]) for h,t in times.items())
                self.assertEqual(d['shared']['site'],min(allowed,key=cost))
                self.assertGreaterEqual(len(d['shared']['users']),2)
                if len(d['fast']['users'])>=2:
                    self.assertEqual(d['fast'],d['shared'])
                else:
                    self.assertTrue(all(r['days']==0 for r in d['fast']['rows']))

    def test_boundaries(self):
        for d in DATA:
            for case in (d['fast'],d['shared']):
                n=sum(d['sizes'].values())
                def crossing(matrix):
                    return sum(v for i,row in enumerate(matrix,1) for j,v in enumerate(row,1)
                               if (i in case['users'])!=(j in case['users']))
                for row in case['rows']:
                    self.assertTrue(0<=row['days']<=f.DAYS)
                    self.assertEqual(crossing(row['split']['links']),0)
                    for key in ('pooled','split','mixedPool','mixedSplit'):
                        result=row[key]
                        self.assertEqual(crossing(result['news']),result['cross'])
                        self.assertEqual(sum(map(sum,result['news'])),result['reach'])
                        self.assertEqual(sum(map(sum,result['links'])),result['learned'])
                        self.assertLessEqual(result['learned'],n)
                        self.assertLessEqual(result['repeats'],result['encounters'])
                        for i,links in enumerate(result['links']):
                            self.assertEqual(links[i],0)
                            self.assertLessEqual(sum(links),d['sizes'][str(i+1)])
                        if key in ('pooled','split'):
                            self.assertLessEqual(result['encounters'],row['visits'])

    def test_single_pool_and_wide(self):
        rec=f.load()[0]
        run=rec['runs'][0]
        case=dict(users=[],seconds={h['id']:0 for h in rec['roster']})
        result=study.simulate(rec,run,7,case,BUILD)
        self.assertEqual(result['pooled'],result['split'])
        self.assertEqual(result['mixedPool'],result['mixedSplit'])
        self.assertEqual(result,study.simulate(rec,run,7,case,BUILD,1))

    def test_no_relay_without_speakers(self):
        rec=f.load()[0]
        t,homes,_=f.bind(rec,rec['runs'][0],7,BUILD,0,f.membership(rec),False)
        p=t.p
        # Every resident routes back to self, so even existing payroll history
        # cannot leak into the independent house-rumour trials.
        for i in range(p.n):
            p.data[16*i+8:16*i+14]=[i]*4+[7,i+1]
        reach,cross,_=study.probe(p,p.data,homes,[1])
        self.assertEqual((reach,cross),(0,0))


if __name__=='__main__':
    unittest.main()
