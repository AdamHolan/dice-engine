import json
from pathlib import Path
import sys
import unittest

import lasting as study

BUILD=Path(sys.argv.pop(1)) if len(sys.argv)>1 else study.audit.f.BUILD


class Lasting(unittest.TestCase):
    def test_replay(self):
        saved=json.loads((study.ROOT/'lasting.json').read_text())
        self.assertEqual(saved,study.run(BUILD))

    def test_migration(self):
        m=study.Memory(256,'three')
        for day in (1,2,3):
            m.update(day,0,1)
        m.update(4,0,2)
        m.update(5,0,2)
        away=study.slots(256,{0,128},True)
        m.move(away)
        self.assertEqual(m.score[0],{1:3})
        self.assertFalse(m.known[1])  # directed encounter
        for day in range(6,181):
            m.update(day,0,-1)
        self.assertEqual(m.best[0],-1)
        self.assertEqual(m.known[0],{1})
        m.update(181,0,129)
        self.assertEqual(m.score[0][129],1)
        m.move(list(range(256)))
        self.assertEqual(m.best[0],-1)
        m.update(182,0,2)
        m.update(183,0,2)
        self.assertEqual(m.update(184,0,1),(False,True,True,True))
        self.assertEqual(m.best[0],1)

    def test_codec(self):
        loc=study.slots(256,{0,128},True)
        for policy,k in study.THRESHOLD.items():
            m=study.Memory(256,policy)
            for slot in range(1,128):
                m.score[0][slot+128]=k-1
            m.known[0]={1,2}
            m.score[0][1]=15
            m.best[0]=1
            saved=study.encode(m,loc)
            again,where=study.reload(policy,saved,m.best)
            self.assertEqual(loc,where)
            self.assertEqual(vars(m),vars(again))
            m.score[0][3]=1
            with self.assertRaises(ValueError):
                study.encode(m,loc)

    def test_venues_and_input_order(self):
        a,rows=study.generate(BUILD,blocks=2,days=250)
        self.assertEqual((a,rows),study.generate(BUILD,blocks=2,days=250,reverse=True))
        cross=0
        for day,row in enumerate(rows,1):
            loc=study.slots(256,a,120<day<=240)
            for i,j in enumerate(row):
                if j>=0:
                    self.assertNotEqual(i,j)
                    self.assertEqual(loc[i]//128,loc[j]//128)
                    cross+=i//128!=j//128
        self.assertGreater(cross,0)
        ids=range(256)
        labels=[0]*256
        labels[1]=labels[128]=9
        labels[2]=labels[129]=10
        places=study.slots(256,{0,128},True)
        pairs=study.meetings(ids,places,labels,list(ids),[[]]*256,1)
        self.assertEqual((pairs[1],pairs[128],pairs[2],pairs[129]),(128,1,-1,-1))


if __name__=='__main__':
    unittest.main()
