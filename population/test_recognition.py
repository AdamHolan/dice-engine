from array import array
from pathlib import Path
import sys
import unittest
import recognition as r
import lifetime as l

build=Path(sys.argv.pop(1))

class ArchiveTests(unittest.TestCase):
    def test_moves(self):
        n=256
        for mobile in (False,True):
            trace=l.stream(build,mobile,3,n)
            ref=l.replay(build,n,3,*trace)['permanent']
            for keys in (range(n),range(0,1<<20,4096)):
                series,_,_=r.replay(build,3,trace,keys)
                for a,b in zip(series,ref):
                    for key in ('records','decisions','dormant'):
                        self.assertEqual(a[key],b[key])

    def test_bitmap_reunion(self):
        n=20
        events=array('h',[-1])*(720*n)
        for day in range(57):
            events[n*day]=day//3+1
        for day in range(19):
            events[n*(700+day)]=day+1
        trace=events,array('H',range(n)),array('I',[1])
        rows,data,off=r.replay(build,2,trace,range(n))
        self.assertEqual((rows[0]['bytes'],rows[0]['dormant']),(19,19))
        self.assertEqual((rows[1]['hits'],data,off[-1]),(19,b'',0))

    def test_bad_keys(self):
        trace=array('h',[-1])*720,array('H',[0,1]),array('I',[1])
        for keys in ([1,1],[0,1<<20]):
            with self.assertRaises(ValueError):
                r.replay(build,1,trace,keys)

if __name__=='__main__':
    unittest.main()
