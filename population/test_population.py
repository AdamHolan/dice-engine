from pathlib import Path
import sqlite3
import sys
import tempfile
import unittest

from pilot import BUILD, EVENT, Population, LOCAL, RELEVANCE, DECAY, RENEW

ROOT = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else BUILD


def create(n=80, seed=42, late=1, wide=0):
    pop = Population(n, seed, 0, late, wide, ROOT)
    pop.generate()
    return pop


class PilotTests(unittest.TestCase):
    def test_small_and_partial_households(self):
        for n in (5, 6, 7, 8, 101):
            pop = create(n)
            pop.advance(40)
            pop.validate()
            for i in range(n):
                self.assertEqual(len(set([i]+pop.record(i)[8:12])), 5)

    def test_layout_equivalence(self):
        for seed in (0, 42, 2**32-1):
            a, b = [create(1001, seed, wide=w) for w in (0,1)]
            self.assertEqual((a.size,b.size), (64,120))
            for step in (0, 7, 1, 2, 20):
                for pop in (a,b):
                    pop.advance(step)
                    pop.validate()
                self.assertEqual(a.summary(), b.summary())
                for i in range(a.n):
                    self.assertEqual(a.record(i), b.record(i))

    def test_paired_histories(self):
        a,b = create(10000, late=0),create(10000)
        for pop in (a,b):
            pop.advance(6)
        self.assertEqual(a.digest(), b.digest())
        for pop in (a,b):
            pop.advance(1)
        self.assertEqual(a.summary()['unpaid'], 0)
        self.assertEqual(a.summary()['informed'], 0)
        self.assertEqual(b.summary()['witnesses'], b.summary()['informed'])
        self.assertEqual(b.packet(0)['knowledge'][0]['source'], 'witnessed')
        self.assertFalse(b.packet(1)['knowledge'])
        b.advance(1)
        self.assertEqual(b.packet(1)['knowledge'][0]['source'], 0)
        self.assertFalse(b.packet(2)['knowledge'])
        b.advance(2)
        a.advance(3)
        self.assertGreater(b.summary()['short_person_days'], a.summary()['short_person_days'])
        self.assertEqual(a.summary()['unpaid'], b.summary()['unpaid'])
        for i in range(a.n):
            if b.record(i)[1] != 0:
                self.assertEqual(a.record(i)[:12], b.record(i)[:12])

    def test_resume_and_isolation(self):
        with tempfile.TemporaryDirectory() as tmp:
            for wide in (0,1):
                path = Path(tmp)/f'{wide}.sqlite'
                a = create(wide=wide)
                a.advance(8)
                a.save(path)
                before = path.read_bytes()
                b = Population.load(path, ROOT)
                self.assertEqual(a.digest(), b.digest())
                b.advance(22)
                full = create(wide=wide)
                full.advance(30)
                self.assertEqual(full.digest(), b.digest())
                with self.assertRaises(FileExistsError):
                    b.save(path)
                self.assertEqual(before, path.read_bytes())
                db = sqlite3.connect(path)
                with db:
                    db.execute('UPDATE pilot SET records=zeroblob(length(records))')
                db.close()
                with self.assertRaises(ValueError):
                    Population.load(path, ROOT)

    def test_bounds(self):
        for n in (-1,0,4,1000001):
            with self.assertRaises(ValueError):
                create(n)
        pop = create()
        with self.assertRaises(ValueError):
            pop.packet(-1)
        with self.assertRaises(ValueError):
            pop.advance(100001)
        pop.data[8] = pop.n
        with self.assertRaises(ValueError):
            pop.validate()



def scenario(n=101, affected=3, pooled=True, history=True, wide=0):
    pop = Population(n, 42, 0, int(bool(affected)), wide, ROOT,
                     affected=affected, pooled=pooled, history=history)
    pop.generate()
    return pop


class HouseholdTests(unittest.TestCase):
    def test_control_and_legacy_read(self):
        pop = create(10000)
        pop.advance(10)
        self.assertEqual(pop.digest(), '7d2f79ee3dc545d0dbe52052d68145a4046a724f2ab5a883fed610d5389c2e0c')
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'e1.sqlite'
            pop.save(path)
            db = sqlite3.connect(path)
            with db:
                db.execute('DROP TABLE policy')
                db.execute('UPDATE pilot SET version=1,digest=?', (pop.checkpoint_digest(1),))
            db.close()
            restored = Population.load(path, ROOT)
            self.assertEqual(restored.digest(), pop.digest())
            self.assertFalse(restored.pooled or restored.history)

    def test_household_transfers_and_ledger(self):
        for n in (5, 6, 7, 8, 101, 10001):
            pop = scenario(n, n//20 + 2)
            opening = [pop.record(i)[6] for i in range(n)]
            for _ in range(15):
                pop.advance(1)
                pop.validate()
            net = [0]*n
            missed = settled = shortages = 0
            for code, actor, other, amount in EVENT.iter_unpack(pop.events):
                kind = code & 255
                if kind == 3:
                    self.assertEqual(actor//4, other//4)
                    self.assertTrue(0 < amount <= 8)
                    net[actor] += amount
                    net[other] -= amount
                if kind == 4:
                    shortages += 1
                if kind == 1:
                    missed += amount
                if kind == 2:
                    settled += amount
            self.assertEqual(missed, settled)
            self.assertEqual(shortages, pop.summary()['short_person_days'])
            self.assertEqual(pop.summary()['informed'], n)
            for i in range(n):
                row = pop.record(i)
                self.assertEqual(opening[i]+row[4]+net[i], row[5]+row[6])

    def test_news_and_history(self):
        a, b = scenario(history=False), scenario()
        for pop in (a,b):
            pop.advance(7)
            self.assertEqual(pop.summary()['witnesses'], pop.summary()['informed'])
            pop.advance(10)
            pop.validate()
        self.assertEqual(a.digest(), b.digest())
        self.assertFalse(a.events)
        for i in range(b.n):
            for event in b.timeline(i):
                if event['event'] == 'report':
                    source = b.record(event['source'])
                    self.assertIn(i, source[8:12])
                    self.assertLess(source[12], event['day'])
                    self.assertEqual(event['day'], b.record(i)[12])
        self.assertGreater(b.summary()['informed'], b.summary()['witnesses'])

    def test_replay_and_layout(self):
        with tempfile.TemporaryDirectory() as tmp:
            a, b = scenario(), scenario(wide=1)
            a.advance(30)
            b.advance(8)
            path = Path(tmp)/'e2.sqlite'
            b.save(path)
            c = Population.load(path, ROOT)
            c.advance(22)
            self.assertEqual(c.events, a.events)
            for i in range(a.n):
                self.assertEqual(a.record(i), c.record(i))
            db = sqlite3.connect(path)
            with db:
                db.execute('UPDATE policy SET events=zeroblob(length(events))')
            db.close()
            with self.assertRaises(ValueError):
                Population.load(path, ROOT)

    def test_policy(self):
        for count in (-1, 8):
            with self.assertRaises(ValueError):
                scenario(101, count)
        a, b, c = scenario(10000,50), scenario(10000,50,False), scenario(10000,0)
        for pop in (a,b,c):
            pop.advance(10)
        self.assertFalse(c.events)
        self.assertLess(a.summary()['short_person_days'], b.summary()['short_person_days'])
        self.assertEqual(a.summary()['informed'], b.summary()['informed'])
        self.assertEqual(a.summary()['unpaid'], c.summary()['unpaid'])
        self.assertEqual(list(a.timeline(0))[1], dict(day=9, event='help', donor=0,
                                                     recipient=1, amount=3))



def network(rules, n=10000, affected=50, wide=0, history=True):
    pop = Population(n, 42, 0, int(bool(affected)), wide, ROOT,
                     affected=affected, pooled=True, history=history, rules=rules)
    pop.generate()
    return pop


class NetworkTests(unittest.TestCase):
    def test_local_links(self):
        for n in (5, 7, 128, 129, 132, 133, 10000):
            pop = network(LOCAL, n, 1)
            control = network(0, n, 1)
            pop.validate()
            coworkers = 0
            for i in range(n):
                row, ref = pop.record(i), control.record(i)
                self.assertEqual(row[:9]+row[12:], ref[:9]+ref[12:])
                self.assertEqual(len({i,*row[8:12]}), 5)
                if n - i//128*128 > 4:
                    self.assertEqual(row[9]//128, i//128)
                    self.assertNotEqual(row[9]//4, i//4)
                coworkers += pop.record(row[10])[1] == row[1]
            if n == 10000:
                self.assertGreater(coworkers, 9900)

    def test_freshness_and_relevance(self):
        control, relevant, ageing, full = [network(r) for r in (0,RELEVANCE,DECAY,7)]
        for pop in (control, relevant, ageing, full):
            pop.advance(8)
            self.assertEqual(pop.packet(0)['knowledge'][0]['source'], 'witnessed')
            self.assertEqual(pop.packet(1)['knowledge'][0]['source'], 'witnessed')
            self.assertEqual(pop.summary()['informed'], control.summary()['informed'])
        self.assertEqual(control.digest(), ageing.digest())
        for pop in (control, relevant, ageing, full):
            pop.advance(22)
            pop.validate()
            stats = pop.audience()
            self.assertEqual(sum(stats['reports_by_slot']),
                             pop.summary()['informed'] - pop.summary()['witnesses'])
            self.assertEqual(pop.summary()['short_person_days'], control.summary()['short_person_days'])
        self.assertLess(ageing.summary()['informed'], control.summary()['informed'])
        self.assertLess(full.summary()['informed'], relevant.summary()['informed'])
        for pop in (relevant, full):
            a = pop.audience()
            self.assertGreater(a['high_reached']/a['high_total'], a['low_reached']/a['low_total'])

    def test_seeded_news_boundaries(self):
        quiet = network(7, affected=0)
        quiet.advance(30)
        self.assertEqual(quiet.summary()['informed'], 0)
        pop = network(7, affected=1)
        pop.advance(8)
        self.assertEqual(pop.packet(1)['knowledge'][0]['source'], 0)
        self.assertFalse(pop.packet(2)['knowledge'])
        pop.advance(22)
        for i in range(pop.n):
            row = pop.record(i)
            if row[13] and row[13] != i+1:
                src = pop.record(row[13]-1)
                self.assertIn(i, src[8:12])
                self.assertLess(src[12], row[12])

    def test_all_rules_resume(self):
        with tempfile.TemporaryDirectory() as tmp:
            for flags in range(16):
                path = Path(tmp)/f'{flags}.sqlite'
                a = network(flags, 401, 2)
                b = network(flags, 401, 2, wide=1)
                a.advance(8)
                a.save(path)
                c = Population.load(path, ROOT)
                self.assertEqual(c.rules, flags)
                c.advance(22)
                b.advance(30)
                self.assertEqual(c.events, b.events)
                self.assertEqual(c.audience(), b.audience())
                for i in range(a.n):
                    self.assertEqual(c.record(i), b.record(i))
            with sqlite3.connect(path) as db:
                db.execute('UPDATE social SET rules=0')
            db.close()
            with self.assertRaises(ValueError):
                Population.load(path, ROOT)

    def test_renewal_is_local(self):
        baseline, renewed = network(7), network(7 | RENEW)
        for pop in (baseline, renewed):
            pop.advance(10)
        self.assertEqual(baseline.digest(), renewed.digest())
        for pop in (baseline, renewed):
            pop.advance(1)
        extra = 0
        for i in range(renewed.n):
            before, after = baseline.record(i), renewed.record(i)
            if before[12]:
                self.assertEqual(before[12], after[12])
            elif after[12]:
                extra += 1
                self.assertEqual(after[12], 11)
                self.assertEqual(renewed.record(after[13]-1)[12], 7)
                self.assertEqual(renewed.packet(i)['knowledge'][0]['event'],
                                 'day 7 payroll disruption')
        self.assertGreater(extra, 0)

    def test_version_two(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = network(0)
            path = Path(tmp)/'e2.sqlite'
            p.advance(8)
            p.save(path)
            with sqlite3.connect(path) as db:
                db.execute('DROP TABLE social')
                db.execute('UPDATE pilot SET version=2,digest=?', (p.checkpoint_digest(2),))
            db.close()
            q = Population.load(path, ROOT)
            p.advance(22)
            q.advance(22)
            self.assertEqual(q.rules, 0)
            self.assertEqual(p.digest(), q.digest())
            self.assertEqual(p.events, q.events)
        with self.assertRaises(ValueError):
            network(16)


if __name__ == '__main__':
    unittest.main()
