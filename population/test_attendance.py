import sys
from pathlib import Path
import unittest
from attendance import Supper,routes,venue

build=Path(sys.argv.pop(1))

class AttendanceTests(unittest.TestCase):
    def test_threshold_and_information(self):
        m=Supper(2,38)
        m.trips=[(160,122),(152,210)]
        m.best=[1,-1]
        labels=[2,1]
        m.choose(1,[0,0],labels)
        self.assertEqual(labels,[2,1])
        m.observe(1,[0,0],labels,[-1,-1])
        for budget,town,expected in [(37,0,2),(38,0,1),(38,1,2)]:
            m.budget=budget
            labels=[2,0]
            m.choose(2,[town,town],labels)
            self.assertEqual(labels,[expected,0])
        m.best=[-1,-1]
        m.choose(2,[0,0],labels)
        self.assertEqual(labels,[2,0])

    def test_matched(self):
        for mode in (False,'matched'):
            m=Supper(6,60,mode)
            m.trips=[(152,210)]*6
            m.best=[1,2,3,4,5,0]
            m.previous=[0]*6
            m.last=[2,1,2,1,1,2]
            labels=[1]*6
            m.choose(2,[0]*6,labels)
            self.assertEqual(labels.count(2),3)
            self.assertEqual(m.stats['extra_seconds'],174)

    def test_live(self):
        self.assertEqual(min(abs(a-b) for a,b in routes()),38)
        def run(budget,shuffle=False):
            m=Supper(340,budget)
            row=venue.run(build,n=340,attendance=m,shuffle=shuffle)[0]
            self.assertEqual(row['wrong'],0)
            return row['behaviour'],m.summary()
        self.assertEqual(run(0)[0],venue.run(build,n=340)[0]['behaviour'])
        a=run(60)
        self.assertEqual(a,run(60,True))
        self.assertGreater(a[1]['detours'],0)
        self.assertGreater(a[1]['walk'],a[1]['extra_seconds'])

if __name__=='__main__':
    unittest.main()
