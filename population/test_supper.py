"""Check C5 against the saved C4 population and C3 terrain."""
import contextlib
import io
import json
import sys
import unittest

import supper as s

f=s.f
BUILD=f.Path(sys.argv.pop(1)) if len(sys.argv)>1 else f.BUILD
DATA=json.loads((f.ROOT/'supper.json').read_text())


class SupperTests(unittest.TestCase):
    def test_baseline_and_totals(self):
        previous=json.loads((f.ROOT/'founding_day.json').read_text())
        self.assertTrue(set(s.TRAIN).isdisjoint(s.TEST))
        self.assertEqual(len(DATA),8)
        for i,d in enumerate(DATA):
            src=previous['results'][i//2]
            self.assertEqual(d['source'],src['source'])
            common=d['cases']['common']
            for mode,case in d['cases'].items():
                self.assertEqual([r['seed'] for r in case['rows']],list(s.TEST))
                for row,base in zip(case['rows'],common['rows'],strict=True):
                    old=src['pairs'][previous['seeds'].index(row['seed'])][i%2]
                    if mode=='common':
                        for key in ('trace','walk','short'):
                            self.assertEqual(row[key],old[key])
                        self.assertEqual(row['visits'],{h:a['visits'][3] for h,a in old['households'].items()})
                    if not case['users']:
                        self.assertEqual(row,base)
                    self.assertEqual(row['other'],sum(row['visits'][str(h)] for h in case['users']))
                    self.assertEqual(row['supper'],sum(case['seconds'][h]*v for h,v in row['visits'].items()))
                    self.assertLessEqual(row['supper'],row['walk'])
                if mode!='moved':
                    self.assertEqual(set(case['users']),{int(h) for h,v in case['seconds'].items()
                                                         if v<common['seconds'][h]})

    def test_shorter_indirect_path_and_ties(self):
        graph={1:{2:6,3:1},2:{1:6,3:2},3:{1:1,2:2}}
        self.assertEqual(s.distances(graph,1),{1:0,2:3,3:1})
        times={1:{0:6,1:2,2:10},2:{0:6,1:12,2:2}}
        self.assertEqual(s.choose(times,0,[2,1],{1:1,2:1}),1)
        self.assertEqual(s.choose(times,0,[1,2],{1:1,2:2}),2)

    def test_saved_sites(self):
        for i,(rec,src) in enumerate(zip(f.load(),[*s.terrain.subsistence.SURVEYS,None],strict=True)):
            world=s.terrain.woods(src) if src else s.terrain.generic()
            for j,run in enumerate(rec['runs']):
                d=DATA[2*i+j]
                times,sites=s.network(world,run)
                self.assertEqual(len(sites),d['candidates'])
                for event in run['history']:
                    h=event['id']
                    self.assertNotIn(event['door'],sites)
                    self.assertTrue(set(sites).isdisjoint(event['footprint']))
                    for mode,k in [('common',0),('moved',1)]:
                        route=event['routes'][k]
                        self.assertEqual(d['cases'][mode]['seconds'][str(h)],(2*route['effort']+124)//125)
                for mode,key in [('demand','demand'),('population','sizes')]:
                    def cost(site):
                        return sum(d[key][str(h)]*min(t[site],t[world['common']]) for h,t in times.items())
                    self.assertEqual(d['cases'][mode]['site'],min(sites,key=cost))

    def test_replay(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(DATA,json.loads(json.dumps(s.experiment(BUILD))))


if __name__=='__main__':
    unittest.main()
