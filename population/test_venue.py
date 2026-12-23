import sys
import unittest
from pathlib import Path
from venue import Archive,group,run,setup

build=Path(sys.argv.pop(1))

class VenueTests(unittest.TestCase):
    def test_diners(self):
        n=170
        towns=[i//85 for i in range(n)]
        labels=[0]*n
        ex=[[] for _ in range(n)]
        def meet():
            return group(reversed(range(n)),towns,labels,range(n),ex,1,'stable')
        labels[90]=labels[140]=900001
        self.assertEqual(meet()[90],140)
        ex[140]=[90]
        self.assertEqual(meet()[140],-1)
        labels[140]=0
        labels[10]=900001
        self.assertEqual(meet(),[-1]*n)

    def test_move_and_reload(self):
        a=Archive(build,range(3))
        b=Archive(build,range(3))
        try:
            for day in range(1,181):
                a.step(day,[1 if day<=3 else 2 if day==4 else -1,-1,-1],
                       [0,128,128] if day==5 else None)
            rows=a.save()
            self.assertEqual(len(rows[0]),10) # one dormant page, no weak tie
            b.load(rows)
            self.assertEqual(rows,b.save())
            self.assertEqual(b.step(181,[1,-1,-1],None)[0],1)
            self.assertEqual(b.save()[0][-1],18) # promoted, score two
        finally:
            a.close()
            b.close()

    def test_evidence(self):
        t=setup(170,30,build,packed=True)
        for _ in range(30):
            t.step()
        t.validate()
        t.p.news[1]=341
        with self.assertRaisesRegex(ValueError,'invalid news'):
            t.validate()

    def test_replay(self):
        a=run(build,n=340,days=240,cap=True)[0]
        b=run(build,n=340,days=240,resume=True,shuffle=True)[0]
        self.assertEqual(a['behaviour'],b['behaviour'])
        self.assertEqual(a['wrong'],0)
        self.assertGreater(a['cross'],0)
        self.assertGreater(a['recognised'],0)

if __name__=='__main__':
    unittest.main()
