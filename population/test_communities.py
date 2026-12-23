"""E5 matched interventions, institutional channels and checkpoint compatibility."""
from pathlib import Path
import sqlite3
import sys
import tempfile
import unittest

from pilot import BUILD, EVENT, Population

ROOT = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else BUILD


def create(flags, n=4099, wide=0, history=True):
    p = Population(n, 42, 0, 1, wide, ROOT, rules=7, pooled=True, affected=max(1, n//200),
                   news=2, history=history, community=flags)
    p.generate()
    return p


class CommunityTests(unittest.TestCase):
    def test_matched_origins(self):
        for n in (5, 129, 4099):
            baseline = create(0, n)
            baseline.advance(7)
            for mask in range(1,8):
                p = create(mask, n)
                p.advance(7)
                self.assertEqual(p.digest(), baseline.digest())
                self.assertEqual(p.topic_counts(), baseline.topic_counts())
                p.validate()
                if mask & 1:
                    for groups in p.community_counts().values():
                        inside = groups['inside']
                        self.assertTrue(not groups['outside']['initial'] or
                                        inside['initial'] == inside['population'])
                else:
                    self.assertEqual(bytes(baseline.news), bytes(p.news))

    def test_bulletins_need_sources_and_respect_boundaries(self):
        a,b = create(3), create(7)
        for p in (a,b):
            p.advance(8)
        self.assertEqual(bytes(a.news), bytes(b.news))
        self.assertEqual(a.events,b.events)
        b.advance(1)
        seen = set()
        for code, actor, other, topic in EVENT.iter_unpack(b.events):
            if code & 255 != 8:
                continue
            self.assertEqual(code >> 8,9)
            self.assertIn(topic,(1,3,4))
            self.assertTrue(b.groups[actor*2] & (1 << topic))
            at = 10*actor+2*(topic-1)
            self.assertFalse(a.news[at])
            self.assertEqual(b.news[at+1], b.n+other+1)
            self.assertTrue(a.news[10*other+2*(topic-1)])
            if topic == 3:
                self.assertEqual(a.record(actor)[1], a.record(other)[1])
            self.assertTrue(any(f['day']==9 and str(f['source']).endswith('notice')
                                for f in b.packet(actor)['knowledge']))
            seen.add(topic)
        self.assertEqual(seen,{1,3,4})
        b.advance(21)
        b.validate()
        for name, groups in b.community_counts().items():
            self.assertEqual(groups['outside']['notice'], 0)
            self.assertEqual(sum(g['initial']+g['personal']+g['notice'] for g in groups.values()),
                             b.topic_counts()[name]['total'])
            if name in ('house_rumour','burglary'):
                self.assertFalse(groups['inside']['notice'])

    def test_interest_and_spending(self):
        a,b = create(1),create(3)
        for p in (a,b):
            p.advance(30)
        self.assertEqual(bytes(a.groups), bytes(b.groups))
        self.assertNotEqual(bytes(a.news), bytes(b.news))
        for i in range(a.n):
            self.assertEqual(a.record(i)[:12], b.record(i)[:12])

    def test_replay(self):
        with tempfile.TemporaryDirectory() as tmp:
            for mask in range(8):
                for day in (6,8,9):
                    p = create(mask, 515)
                    p.advance(day)
                    path = Path(tmp)/f'{mask}-{day}.sqlite'
                    p.save(path)
                    q = Population.load(path, ROOT)
                    q.advance(30-day)
                    q.validate()
                    ref = create(mask, 515, wide=1)
                    ref.advance(30)
                    self.assertEqual(q.events,ref.events)
                    self.assertEqual(bytes(q.news),bytes(ref.news))
                    self.assertEqual(q.community_counts(),ref.community_counts())
                    for i in range(q.n):
                        self.assertEqual(q.record(i),ref.record(i))
            with sqlite3.connect(path) as db:
                db.execute('UPDATE community SET flags=1')
            db.close()
            with self.assertRaises(ValueError):
                Population.load(path, ROOT)

    def test_legacy_and_bounds(self):
        with self.assertRaises(ValueError):
            create(8)
        with self.assertRaises(ValueError):
            Population(80,42,0,1,0,ROOT,news=2,community=2)
        with tempfile.TemporaryDirectory() as tmp:
            p = create(0)
            p.advance(8)
            path = Path(tmp)/'v4.sqlite'
            p.save(path)
            with sqlite3.connect(path) as db:
                db.execute('DROP TABLE community')
                db.execute('UPDATE pilot SET version=4,digest=?',(p.checkpoint_digest(4),))
            db.close()
            q = Population.load(path,ROOT)
            q.advance(22)
            p.advance(22)
            self.assertEqual(p.checkpoint_digest(),q.checkpoint_digest())


if __name__ == '__main__':
    unittest.main()
