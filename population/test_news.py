"""E4 knowledge, competition and checkpoint regressions."""
from collections import Counter
from pathlib import Path
import sqlite3
import sys
import tempfile
import unittest

from pilot import BUILD, EVENT, Population

ROOT = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else BUILD


def world(mode, *, wide=0, history=True, n=5001, rules=7):
    pop = Population(n, 42, 0, 1, wide, ROOT, affected=max(1, n//200), pooled=True,
                     history=history, rules=rules, news=mode)
    pop.generate()
    return pop


class StoryTests(unittest.TestCase):
    def test_competing_budget(self):
        control, parallel, shared = [world(i) for i in range(3)]
        for pop in (control, parallel, shared):
            pop.advance(30)
            pop.validate()
            self.assertEqual(pop.summary()['unpaid'], control.summary()['unpaid'])
        self.assertEqual(control.digest(), parallel.digest())
        for pop in (parallel, shared):
            used = Counter()
            known = {}
            for code, actor, source, topic in EVENT.iter_unpack(pop.events):
                day, kind = code >> 8, code & 255
                if kind not in (1,5,6,7):
                    continue
                if kind in (1,5):
                    topic = 0
                if kind in (5,7):
                    self.assertIn(actor, pop.record(source)[8:12])
                    self.assertLess(known[source,topic], day)
                    used[source,day] += 1
                self.assertNotIn((actor,topic), known)
                known[actor,topic] = day
            if pop is shared:
                self.assertEqual(max(used.values()), 1)
            else:
                self.assertGreater(max(used.values()), 1)
            self.assertEqual(len(known), sum(row['total'] for row in pop.topic_counts().values()))
        self.assertGreater(len(parallel.events), len(shared.events))

    def test_independent_packets(self):
        p = world(2, n=10000)
        p.advance(6)
        self.assertTrue(all(not x['total'] for x in p.topic_counts().values()))
        p.advance(1)
        self.assertEqual(len(p.packet(0)['knowledge']), 2)
        self.assertEqual(len(p.packet(1)['knowledge']), 1)
        p.advance(1)
        self.assertIn(dict(event='a local musician is drawing crowds', day=8, source=0),
                      p.packet(1)['knowledge'])
        self.assertIn(dict(day=8,event='relay',topic='musician',source=0), list(p.timeline(1)))
        p.advance(22)
        self.assertTrue(any('unverified' in fact['event'] for i in range(100)
                            for fact in p.packet(i)['knowledge']))
        totals = Counter()
        for b in range((p.n+127)//128):
            counts = p.topic_counts(b)
            totals.update({k:v['total'] for k,v in counts.items()})
        self.assertEqual(totals, {k:v['total'] for k,v in p.topic_counts().items()})
        with self.assertRaises(ValueError):
            p.topic_counts(-1)

    def test_replay_modes_and_layouts(self):
        with tempfile.TemporaryDirectory() as tmp:
            for mode in (1,2):
                path = Path(tmp)/f'{mode}.sqlite'
                a, b = world(mode), world(mode,wide=1)
                a.advance(8)
                a.save(path)
                c = Population.load(path, ROOT)
                c.advance(22)
                b.advance(30)
                self.assertEqual(c.events, b.events)
                self.assertEqual(bytes(c.news), bytes(b.news))
                for i in range(c.n):
                    self.assertEqual(c.record(i), b.record(i))
                fresh = world(mode, history=False)
                fresh.advance(30)
                self.assertEqual(c.digest(), fresh.digest())
                self.assertEqual(bytes(c.news), bytes(fresh.news))
                self.assertFalse(fresh.events)
                c.generate()
                self.assertFalse(any(c.news))
                with sqlite3.connect(path) as db:
                    db.execute('UPDATE news SET memories=zeroblob(length(memories))')
                db.close()
                with self.assertRaises(ValueError):
                    Population.load(path, ROOT)

    def test_legacy_and_invalid(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = world(0)
            path = Path(tmp)/'v3.sqlite'
            p.advance(8)
            p.save(path)
            with sqlite3.connect(path) as db:
                db.execute('DROP TABLE news')
                db.execute('UPDATE pilot SET version=3,digest=?', (p.checkpoint_digest(3),))
            db.close()
            q = Population.load(path, ROOT)
            p.advance(22)
            q.advance(22)
            self.assertEqual(p.digest(), q.digest())
            self.assertEqual(p.events, q.events)
        with self.assertRaises(ValueError):
            world(3)
        for mode in (1,2):
            p = world(mode,n=5,rules=15)
            p.advance(30)
            p.validate()
            p.news[1] = 6
            with self.assertRaises(ValueError):
                p.validate()


if __name__ == '__main__':
    unittest.main()
