"""Disposable population experiment. Run make population first."""
import argparse
import ctypes as c
import hashlib
import json
import mmap
from pathlib import Path
import resource
import sqlite3
import statistics
import struct
import sys
import time

BUILD = Path(__file__).resolve().parents[1] / 'build'
VERSION = 5
ORIGINS, INTERESTS, BULLETINS = 1, 2, 4
MODES = ('off', 'parallel', 'shared')
TOPICS = ('payroll', 'festival', 'burglary', 'development', 'musician', 'house_rumour')
REPORTS = ('', 'a religious festival is coming', 'a burglary was reported',
           'a property development is disputed', 'a local musician is drawing crowds',
           'unverified rumour about an aristocratic household')
LOCAL, RELEVANCE, DECAY, RENEW = 1, 2, 4, 8
U = c.c_uint32


class Journal(c.Structure):
    _fields_ = [('words', c.POINTER(U)), ('count', U)]


EVENT = struct.Struct('<4I')
KINDS = ('', 'missed', 'settled', 'help', 'short', 'report', 'initial', 'relay', 'notice')


def elapsed(start):
    return (time.perf_counter() - start) * 1000


def check(config):
    n, seed, day, delay, wide = config
    if not (all(type(x) is int for x in config) and 5 <= n <= 1_000_000
            and 0 <= seed < 2**32 and 0 <= day <= 100_000
            and delay in (0, 1) and wide in (0, 1) and sys.byteorder == 'little'):
        raise ValueError('invalid parameters or unsupported byte order')


class Population:
    def __init__(self, n, seed, day, delay, wide, build=BUILD, *,
                 affected=None, pooled=False, history=False, rules=0, news=0, community=0):
        check((n, seed, day, delay, wide))
        self.n, self.seed, self.day, self.delay, self.wide = n, seed, day, delay, wide
        self.affected = delay if affected is None else affected
        if (type(self.affected) is not int or not 0 <= self.affected <= n // 20 + 2
                or bool(self.affected) != bool(delay) or pooled not in (0, 1)
                or history not in (0, 1)):
            raise ValueError('invalid workplace count or policy')
        self.pooled = bool(pooled)
        self.history = bool(history)
        if type(rules) is not int or not 0 <= rules <= 15:
            raise ValueError('invalid social rules')
        if type(news) is not int or not 0 <= news < len(MODES):
            raise ValueError('invalid news mode')
        if (type(community) is not int or not 0 <= community <= 7
                or (community and not news)
                or (community & INTERESTS and not rules & RELEVANCE)):
            raise ValueError('community rules require news and shared interests require relevance')
        self.community = community
        self.groups = (c.c_uint8 * (2*n))() if community else None
        self.sources = (U * (n//20+2))() if community & BULLETINS else None
        self.mode = news
        self.news = (U * (10*n))() if news else None
        self.rules = rules
        self.events = bytearray()
        self.lib = c.CDLL(str(build / ('population-wide.so' if wide else 'population.so')))
        self.lib.resident_size.restype = c.c_size_t
        self.size = self.lib.resident_size()
        if self.size != (120 if wide else 64):
            raise ValueError('unexpected record size')
        self.data = (U * (n * self.size // 4))()
        for name, count in [('populate', 2), ('economy', 4), ('social', 4), ('validate', 5), ('localize', 2)]:
            fn = getattr(self.lib, name)
            fn.argtypes = [c.c_void_p] + [U] * count
            if name in ('economy', 'social'):
                fn.argtypes += [c.POINTER(Journal)]
            fn.restype = c.c_int if name in ('validate','localize') else None
        self.lib.social.argtypes += [c.c_void_p, U, c.c_void_p, U, c.POINTER(U)]
        self.lib.communities.argtypes = [c.c_void_p, c.c_void_p, U, U, U]
        self.lib.communities.restype = c.c_int
        self.lib.community_counts.argtypes = [c.c_void_p, c.c_void_p, U, c.POINTER(U)]
        self.lib.community_counts.restype = None
        self.lib.validate_news.argtypes = [c.c_void_p, c.c_void_p, U, U, U, U, c.c_void_p, U]
        self.lib.validate_news.restype = c.c_int
        self.lib.news_counts.argtypes = [c.c_void_p, c.c_void_p, U, c.POINTER(U), U]
        self.lib.news_counts.restype = None
        self.lib.totals.argtypes = [c.c_void_p, U, c.POINTER(c.c_uint64)]
        self.lib.totals.restype = None
        self.lib.audience.argtypes = self.lib.totals.argtypes
        self.lib.audience.restype = None

    def generate(self):
        self.events.clear()
        if self.mode:
            c.memset(self.news, 0, c.sizeof(self.news))
        self.day = 0
        self.lib.populate(self.data, self.n, self.seed)
        if self.rules & LOCAL and not self.lib.localize(self.data, self.n, self.seed):
            raise MemoryError('group membership allocation failed')

        self.prepare_groups()

    def prepare_groups(self):
        if self.community and not self.lib.communities(
                self.data, self.groups, self.n, self.seed, self.community):
            raise MemoryError('community allocation failed')

    def community_counts(self):
        if not self.mode:
            return {}
        groups = self.groups
        if groups is None:
            # Classify E4 for matched diagnostics without changing simulation.
            groups = (c.c_uint8 * (2*self.n))()
            if not self.lib.communities(self.data, groups, self.n, self.seed, 0):
                raise MemoryError('community allocation failed')
        data = (U * 40)()
        self.lib.community_counts(self.news, groups, self.n, data)
        result = {}
        for t, name in enumerate(TOPICS[1:]):
            result[name] = {}
            for j, cohort in enumerate(('outside', 'inside')):
                offset = t*8 + j*4
                result[name][cohort] = dict(zip(('population','initial','personal','notice'),
                                                data[offset:offset+4]))
        return result

    def validate(self):
        if not self.lib.validate(self.data, self.n, self.day, self.seed, self.affected, self.pooled):
            raise ValueError('invalid population state')

        if self.mode and not self.lib.validate_news(self.data, self.news, self.n, self.seed,
                                                     self.day, self.mode, self.groups, self.community):
            raise ValueError('invalid topic provenance')

    def advance(self, days):
        if not 0 <= days <= 100_000 - self.day:
            raise ValueError('simulation day out of range')
        # Reserve a reusable daily buffer. Untouched pages stay uncommitted.
        log = Journal()
        if self.history and days:
            # Up to three economic events and six news records per resident.
            buf = mmap.mmap(-1, (9 if self.mode else 4) * self.n * EVENT.size)
            log.words = c.pointer(U.from_buffer(buf))
        times = []
        for _ in range(days):
            self.day += 1
            start = time.perf_counter()
            log.count = 0
            self.lib.economy(self.data, self.n, self.day, self.affected, self.pooled, log)
            mid = time.perf_counter()
            self.lib.social(self.data, self.n, self.day, self.seed, self.rules, log, self.news, self.mode,
                            self.groups, self.community, self.sources)
            end = time.perf_counter()
            if log.count:
                self.events.extend(memoryview(buf)[:log.count * EVENT.size])
            times.append(((mid-start)*1000, (end-mid)*1000, elapsed(end)))
        return times

    def summary(self):
        counts = (c.c_uint64 * 5)()
        self.lib.totals(self.data, self.n, counts)
        return dict(zip(('unpaid', 'short_person_days', 'informed', 'witnesses',
                         'households_ever_short'), counts))

    def audience(self):
        counts = (c.c_uint64 * 9)()
        self.lib.audience(self.data, self.n, counts)
        return dict(low_total=counts[0], low_reached=counts[1],
                    high_total=counts[2], high_reached=counts[3],
                    reports_by_slot=counts[4:8], cross_block=counts[8])

    def topic_counts(self, block=None):
        if not self.mode:
            return {}
        blocks = (self.n + 127)//128
        if block is not None and not 0 <= block < blocks:
            raise ValueError('unknown block')
        counts = (U * (12 * blocks))()
        self.lib.news_counts(self.data, self.news, self.n, counts, 1)
        if block is not None:
            counts = counts[12*block:12*(block+1)]
        return {name: dict(initial=sum(counts[t*2::12]), total=sum(counts[t*2+1::12]))
                for t, name in enumerate(TOPICS)}

    def record(self, i):
        if not 0 <= i < self.n:
            raise ValueError('unknown resident')
        stride = self.size // 4
        row = self.data[i*stride:(i+1)*stride]
        if not self.wide:
            row[14:] = [(row[14+j//8] >> (4*(j % 8))) & 15 for j in range(16)]
        return row

    def packet(self, i):
        row = self.record(i)
        facts = []
        if row[12]:
            source = row[13]-1
            event = ('workplace 0 missed day 7 payroll' if self.affected == 1
                     else 'day 7 payroll disruption')
            facts.append(dict(event=event, day=row[12],
                              source='witnessed' if source == i else source))
        if self.mode:
            for t in range(1, len(TOPICS)):
                off = 10*i + 2*(t-1)
                day, source = self.news[off:off+2]
                if day:
                    if source > self.n:
                        label = 'workplace notice' if t == 3 else 'association notice'
                    else:
                        label = 'initial report' if source == i+1 else source-1
                    facts.append(dict(event=REPORTS[t], day=day, source=label))
        return dict(id=i, household=row[0], workplace=row[1], balance=row[6],
                    frugality=row[14], sociability=row[15], payroll_interest=row[16], knowledge=facts)

    def timeline(self, i):
        self.record(i)
        for code, actor, other, amount in EVENT.iter_unpack(self.events):
            kind = code & 255
            if actor != i and not (kind == 3 and other == i):
                continue
            item = dict(day=code >> 8, event=KINDS[kind])
            if kind in (1, 2):
                item['workplace'] = other
            elif kind == 3:
                item.update(donor=other, recipient=actor)
            elif kind == 5:
                item['source'] = other
            elif kind in (6,7,8):
                item['topic'] = TOPICS[amount]
                if kind == 8:
                    item['contributor'] = other
                if kind == 7:
                    item['source'] = other
                amount = 0
            if amount:
                item['amount'] = amount
            yield item

    def digest(self):
        return hashlib.sha256(self.data).hexdigest()

    def checkpoint_digest(self, version=VERSION):
        h = hashlib.sha256(struct.pack('<6I', version, self.n, self.seed, self.day,
                                       self.delay, self.wide))
        h.update(self.data)
        if version >= 2:
            h.update(struct.pack('<3I', self.affected, self.pooled, self.history))
            h.update(self.events)
        if version >= 3:
            h.update(struct.pack('<I', self.rules))
        if version >= 4:
            h.update(struct.pack('<I', self.mode))
            if self.mode:
                h.update(self.news)
        if version >= 5:
            h.update(struct.pack('<I', self.community))
        return h.hexdigest()

    def save(self, path):
        self.validate()
        # Never open a pre-existing file for writing, even an empty one.
        with path.open('xb'):
            pass
        db = sqlite3.connect(path)
        try:
            with db:
                db.execute('CREATE TABLE community(flags INTEGER NOT NULL)')
                db.execute('INSERT INTO community VALUES(?)', (self.community,))
                db.execute('CREATE TABLE news(mode INTEGER, memories BLOB)')
                db.execute('INSERT INTO news VALUES(?,?)',
                           (self.mode, memoryview(self.news) if self.mode else b''))
                db.execute('CREATE TABLE social(rules INTEGER NOT NULL)')
                db.execute('INSERT INTO social VALUES(?)', (self.rules,))
                db.execute('CREATE TABLE policy(affected,pooled,history,events BLOB)')
                db.execute('INSERT INTO policy VALUES(?,?,?,?)',
                           (self.affected, self.pooled, self.history, memoryview(self.events)))
                db.execute('CREATE TABLE pilot(version,n,seed,day,delay,wide,digest,records BLOB)')
                db.execute('INSERT INTO pilot VALUES(?,?,?,?,?,?,?,?)',
                           (VERSION, self.n, self.seed, self.day, self.delay, self.wide,
                            self.checkpoint_digest(), memoryview(self.data)))
        finally:
            db.close()

    @classmethod
    def load(cls, path, build=BUILD):
        db = sqlite3.connect(path.resolve().as_uri()+'?mode=ro', uri=True)
        try:
            rows = db.execute('SELECT version,n,seed,day,delay,wide,digest,length(records) '
                              'FROM pilot LIMIT 2').fetchall()
            if len(rows) != 1 or rows[0][0] not in (1, 2, 3, 4, VERSION):
                raise ValueError('unknown checkpoint')
            version, n, seed, day, delay, wide, digest, length = rows[0]
            affected, pooled, history, events = delay, 0, 0, b''
            if version >= 2:
                policy = db.execute('SELECT affected,pooled,history,events FROM policy LIMIT 2').fetchall()
                if len(policy) != 1:
                    raise ValueError('invalid policy')
                affected, pooled, history, events = policy[0]
                if (not isinstance(events, bytes) or len(events) % EVENT.size
                        or (events and not history)):
                    raise ValueError('invalid journal')
            rules = 0
            if version >= 3:
                social = db.execute('SELECT rules FROM social LIMIT 2').fetchall()
                if len(social) != 1:
                    raise ValueError('invalid social settings')
                rules = social[0][0]
            mode, memories = 0, b''
            if version >= 4:
                rows = db.execute('SELECT mode,memories FROM news LIMIT 2').fetchall()
                if len(rows) != 1:
                    raise ValueError('missing news state')
                mode, memories = rows[0]
            community = 0
            if version >= 5:
                rows = db.execute('SELECT flags FROM community LIMIT 2').fetchall()
                if len(rows) != 1:
                    raise ValueError('missing community settings')
                community = rows[0][0]
            obj = cls(n, seed, day, delay, wide, build, affected=affected, rules=rules, news=mode,
                      community=community,
                      pooled=pooled, history=history)
            if not isinstance(memories, bytes) or len(memories) != (40*n if mode else 0):
                raise ValueError('invalid news memory length')
            if mode:
                c.memmove(obj.news, memories, len(memories))
            obj.events.extend(events)
            if length != c.sizeof(obj.data):
                raise ValueError('bad checkpoint length')
            raw = db.execute('SELECT records FROM pilot').fetchone()[0]
            if not isinstance(raw, bytes) or len(raw) != length:
                raise ValueError('damaged checkpoint')
            c.memmove(obj.data, raw, length)
            if obj.checkpoint_digest(version) != digest:
                raise ValueError('damaged checkpoint')
            obj.prepare_groups()
            obj.validate()
            return obj
        finally:
            db.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--load', type=Path)
    parser.add_argument('--save', type=Path)
    parser.add_argument('--count', type=int)
    parser.add_argument('--seed', type=int)
    parser.add_argument('--days', type=int, help='additional days, default 10 or 0 on load')
    parser.add_argument('--wide', action='store_true')
    shock = parser.add_mutually_exclusive_group()
    shock.add_argument('--late', action='store_true')
    shock.add_argument('--affected', type=int, help='number of workplaces missing day 7 payroll')
    parser.add_argument('--pooled', action='store_true', help='share essentials by household')
    parser.add_argument('--history', action='store_true', help='keep sparse developer event records')
    parser.add_argument('--local', action='store_true', help='block, workplace and association contacts')
    parser.add_argument('--relevance', action='store_true', help='weight sharing by speaker and audience')
    parser.add_argument('--decay', action='store_true', help='reduce sharing as the incident ages')
    parser.add_argument('--renew-on-payment', action='store_true',
                        help='give direct witnesses fresh interest after back pay')
    parser.add_argument('--news', choices=MODES[1:], help='per-topic or shared outgoing budget')
    parser.add_argument('--origins', action='store_true', help='cluster initial reports by group')
    parser.add_argument('--interests', action='store_true', help='blend personal and group interests')
    parser.add_argument('--bulletins', action='store_true', help='day-nine institutional notices')
    parser.add_argument('--block', type=int, help='inspect one synthetic block of 128 residents')
    parser.add_argument('--inspect', type=int, nargs='+', default=[])
    args = parser.parse_args()
    community = ORIGINS * args.origins | INTERESTS * args.interests | BULLETINS * args.bulletins
    rules = LOCAL * args.local | RELEVANCE * args.relevance | DECAY * args.decay | RENEW * args.renew_on_payment
    start = time.perf_counter()
    try:
        if args.load:
            if (args.count is not None or args.seed is not None or args.late or args.wide
                    or args.affected is not None or args.pooled or args.history or rules or args.news or community):
                parser.error('loaded runs inherit count, seed, delay, layout and policy')
            pop = Population.load(args.load)
        else:
            pop = Population(10000 if args.count is None else args.count,
                             42 if args.seed is None else args.seed, 0, int(bool(args.late or args.affected)),
                             int(args.wide), affected=args.affected, pooled=args.pooled,
                             history=args.history, rules=rules, community=community,
                             news=MODES.index(args.news or 'off'))
            pop.generate()
        ms = {'load' if args.load else 'generate': elapsed(start)}
        times = pop.advance(args.days if args.days is not None else (0 if args.load else 10))
        if times:
            daily = list(map(sum, times))
            ms.update(daily_median=statistics.median(daily), daily_max=max(daily),
                      economy_mean=statistics.mean(x for x,y,z in times),
                      social_mean=statistics.mean(y for x,y,z in times),
                      journal_copy_mean=statistics.mean(z for x,y,z in times))
        pop.validate()
        if args.block is not None and not pop.mode:
            parser.error('--block requires a news experiment')
        block = pop.topic_counts(args.block) if args.block is not None else None
        packets = [pop.packet(i) for i in args.inspect]
        if args.save:
            start = time.perf_counter()
            pop.save(args.save)
            ms['save'] = elapsed(start)
        print(json.dumps(dict(version=VERSION, seed=pop.seed, n=pop.n, day=pop.day,
                              community=pop.community, cohorts=pop.community_counts(),
                              news=MODES[pop.mode], topics=pop.topic_counts(), block=block,
                              news_bytes=c.sizeof(pop.news) if pop.mode else 0,
                              news_sha256=hashlib.sha256(pop.news).hexdigest() if pop.mode else None,
                              rules=pop.rules, audience=pop.audience(),
                              affected=pop.affected, pooled=pop.pooled, history=pop.history,
                              events=len(pop.events)//EVENT.size, history_bytes=len(pop.events),
                              history_sha256=hashlib.sha256(pop.events).hexdigest(),
                              timelines={i:list(pop.timeline(i)) for i in args.inspect} if pop.history else {},
                              late=bool(pop.delay), bytes_each=pop.size, **pop.summary(),
                              records_sha256=pop.digest(), ms={k:round(v,4) for k,v in ms.items()},
                              peak_rss_kib=resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,
                              residents=packets)))
    except (ValueError, OSError, sqlite3.Error) as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    main()
