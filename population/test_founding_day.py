"""C4 regression and counterfactuals."""
from random import Random
import sys
import unittest

import founding_day as f

BUILD = f.Path(sys.argv.pop(1)) if len(sys.argv)>1 else f.BUILD


class Founding(unittest.TestCase):
    def test_interleaved_pool(self):
        # IDs 0 and 4 live together. ID 1 next door must receive nothing.
        for wide in (0,1):
            t=f.Economy(7,42,'late',build=BUILD,wide=wide)
            t.bind_households(list(enumerate([3,8,8,8,3,8,10])))
            p=t.p
            stride=p.size//4
            self.assertEqual(p.data[8],4)
            for i,b in enumerate([0,0,8,8,16,8,8]):
                p.data[i*stride+6]=b
            self.assertTrue(p.lib.household_day(p.data,t.accounts,7,1,1,1,t.members))
            self.assertEqual(p.data[7::stride],[0,1,0,0,0,0,0])
            self.assertEqual(p.data[6::stride],[0]*7)

    def test_validation(self):
        t=f.Economy(7,42,'late',build=BUILD)
        p=t.p
        pairs=list(enumerate([3,8,8,8,3,8,10]))
        for bad in (pairs[:-1],pairs[:-1]+pairs[:1],pairs+[(7,1)]):
            with self.assertRaises(ValueError):
                t.bind_households(bad)
        t.bind_households(pairs)
        before=bytes(p.data)
        t.members[1]=t.members[0]
        with self.assertRaises(ValueError):
            t.step()
        self.assertEqual((p.day,bytes(p.data)),(0,before))
        t.bind_households(pairs)
        t.step()
        t.validate()
        # Preserve the global balance but move a unit between households.
        p.data[6]+=1
        p.data[22]-=1
        with self.assertRaisesRegex(ValueError,'unbalanced'):
            t.validate()

    def test_visits(self):
        for record in f.load():
            pairs=f.membership(record)
            # Remap home labels across IDs, then reorder input rows separately.
            rng=Random(27)
            labels=[h for _,h in pairs]
            rng.shuffle(labels)
            remapped=list(enumerate(labels))
            shuffled=remapped.copy()
            rng.shuffle(shuffled)
            run=record['runs'][0]
            t,homes,trips=f.bind(record,run,7,BUILD,0,shuffled,False)
            self.assertEqual(homes,labels)
            for i,h in enumerate(labels):
                self.assertEqual(t.visits[15*i:15*i+15:3],[s*10000//240 for s in trips[h]])
            a=f.simulate(record,run,7,BUILD,pairs=remapped)
            self.assertEqual(a,f.simulate(record,run,7,BUILD,pairs=shuffled))
            self.assertEqual(a,f.simulate(record,run,7,BUILD,1,shuffled))

    def test_distance_control(self):
        for record in f.load():
            for seed in f.SEEDS:
                a,b=[f.simulate(record,run,seed,BUILD,neutral=True) for run in record['runs']]
                for key in ('trace','visits','fees','shifts','short'):
                    self.assertEqual(a[key],b[key])
                self.assertNotEqual(a['walk'],b['walk'])

    def test_replay(self):
        report=f.json.loads((f.ROOT/'founding_day.json').read_text())
        result=f.json.loads(f.json.dumps(f.experiment(BUILD)))
        self.assertEqual(report,result)
        for trial in result['results']:
            for a,b in trial['pairs']:
                self.assertNotEqual(a['trace'],b['trace'])
                for r in (a,b):
                    self.assertEqual(r['shifts'],r['visits'][1])
                    self.assertEqual(r['walk'],sum(h['seconds'] for h in r['households'].values()))


if __name__=='__main__':
    unittest.main()
