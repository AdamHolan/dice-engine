from contextlib import closing
import ctypes as c
from pathlib import Path
import sqlite3
import sys
import tempfile
import unittest

from terrain import BUILD, COUNT, FIELDS, H, W, fields, generate, load, sample, save

ROOT = Path(sys.argv.pop(1)) if len(sys.argv)>1 else BUILD


class Landscape(unittest.TestCase):
    def test_determinism_and_buffer(self):
        a=generate(42,ROOT)
        self.assertEqual(a,generate(42,ROOT))
        self.assertNotEqual(a,generate(43,ROOT))
        fn=c.CDLL(str(ROOT/'landscape.so')).landscape
        self.assertEqual(fn(0,None,0),0)
        with self.assertRaises(ValueError):
            generate(-1,ROOT)

    def test_drainage(self):
        for seed in (0,1,42,2**32-1):
            f=fields(generate(seed,ROOT))
            upstream=[1]*COUNT
            outlets=0
            for i,j in enumerate(f['downstream']):
                self.assertGreaterEqual(f['surface'][i],f['bed'][i])
                if i==j:
                    self.assertTrue(i%W in (0,W-1) or i//W in (0,H-1))
                    outlets+=f['area'][i]
                else:
                    self.assertLessEqual(abs(j%W-i%W),1)
                    self.assertLessEqual(abs(j//W-i//W),1)
                    self.assertLessEqual(f['surface'][j],f['surface'][i])
                    self.assertGreater(f['area'][j],f['area'][i])
                    upstream[j]+=f['area'][i]
            self.assertEqual(outlets,COUNT)
            self.assertEqual(tuple(upstream),f['area'])

    def test_land_and_water(self):
        f=fields(generate(42,ROOT))
        for name in FIELDS[7:]:
            self.assertTrue(0<=min(f[name])<=max(f[name])<=100)
        for i,w in enumerate(f['water']):
            self.assertEqual(w!=0,f['distance'][i]==0)
            if w:
                for k in ('home','field','access','mill','grove','lookout'):
                    self.assertEqual(f[k][i],0)
                self.assertEqual(f['travel'][i],75 if f['ford'][i] else 100)
            if f['ford'][i]:
                self.assertEqual(w,1)
                j=f['downstream'][i]
                bank=(j%W-i%W)*W-(j//W-i//W)
                self.assertFalse(f['water'][i-bank] or f['water'][i+bank])

    def test_subsample(self):
        data=generate(7,ROOT)
        f=fields(data)
        self.assertEqual(sample(data,1600,1280)['bed'],f['bed'][-1])
        self.assertEqual(sample(data,5,5)['bed'],sum(f['bed'][i] for i in (0,1,W,W+1))/4)
        with self.assertRaises(ValueError):
            sample(data,1601,0)

    def test_snapshot_isolation(self):
        with tempfile.TemporaryDirectory() as directory:
            db=Path(directory)/'terrain.db'
            data=generate(1,ROOT)
            key=save(db,1,data)
            self.assertEqual(save(db,1,data),key)
            alt=save(db,2,generate(2,ROOT))
            self.assertNotEqual(key,alt)
            self.assertEqual(load(db,key),(1,data))
            with closing(sqlite3.connect(db)) as con, con:
                self.assertEqual(con.execute('SELECT count(*) FROM terrain').fetchone()[0],2)
                con.execute('UPDATE terrain SET seed=3 WHERE id=?',(alt,))
            with self.assertRaises(ValueError):
                load(db,alt)
            self.assertEqual(load(db,key),(1,data))


if __name__=='__main__':
    unittest.main()
