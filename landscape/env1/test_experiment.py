"""Cross-worker proofs on the frozen sample, independent of the atlas renderer."""
import base64
import json
import struct
import unittest

import experiment
import inputs
import travel


def paths(edges, query):
    """Enumerate all simple paths. Small oracle independent of the native route solver."""
    def walk(node, seen, legs, elapsed):
        if node == query['end']:
            yield elapsed, legs
            return
        for e in edges:
            for i, key in enumerate(('a', 'b')):
                dst = e['b' if i == 0 else 'a']
                cost = e['seconds'][query['mode']][i]
                if node == e[key] and dst not in seen and cost is not None:
                    yield from walk(dst, seen | {dst}, legs + [e['id']], elapsed + cost)
    return list(walk(query['start'], {query['start']}, [], 0))


class Joined(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cases = [experiment.evaluate(inputs.make_site(s)) for s in inputs.SEEDS]

    def test_denominator_and_shape(self):
        summary = experiment.summarize(self.cases)
        self.assertEqual([c['seed'] for c in self.cases], list(range(100)))
        self.assertEqual(summary['rejected'], [9, 44, 57, 58])
        self.assertEqual((summary['eligible'],summary['joined']), (96,44))
        self.assertEqual(len(summary['blind']), 52)
        self.assertIn(inputs.DEMO, summary['blind'])
        self.assertEqual(len(summary['without_road']), 8)
        for k in ('outbound', 'return'):
            self.assertEqual(summary[k]['counts'],
                             dict(unchanged=51, unreachable=4, opened=4, faster=37))
            self.assertEqual(summary[k]['slower_cut'], [24,25,74])
        self.assertEqual(len(summary['straight']), 44)
        for c in self.cases:
            if c['rejection']:
                self.assertNotIn('phases',c)
                continue
            crews = c['histories']['working']['crews']
            a,b = (crews[k]['path'] for k in ('west','east'))
            contacts = [p for p in a if p in b]
            self.assertEqual(sorted(contacts),c['contacts'])
            if contacts:
                self.assertEqual(len(contacts),1)
                # Walk only to the actual contact. A subsequent blind tail can bend.
                chain = a[:a.index(contacts[0])+1] + b[:b.index(contacts[0])][::-1]
                self.assertEqual([p[:2] for p in chain],
                                 [[a[0][0]+10*i,a[0][1]] for i in range(17)])

    def test_all_route_witnesses(self):
        for c in self.cases:
            if c['rejection']:
                continue
            surface = c['surface']['edges']
            for phase, state in c['phases'].items():
                interior = c['histories'][state['history']]
                block = interior['block'] if phase == 'blocked' else None
                open_edges = [e for e in interior['edges'] if not block or e['id'] != block['edge']]
                for q, answer in zip(experiment.QUERIES, state['answers'], strict=True):
                    known = [] if q['actor']=='resident' and phase!='reported' else open_edges
                    self.assertEqual(answer['known_open'], sorted(e['id'] for e in known))
                    for key, group in [('possible',open_edges),('chosen',known)]:
                        options = paths(surface+group, q)
                        actual = answer[key]
                        if not options:
                            self.assertEqual(actual, dict(seconds=None,legs=[]))
                            continue
                        self.assertEqual(actual['seconds'], min(t for t,_ in options))
                        self.assertIn((actual['seconds'], actual['legs']), options)
            for i, cut in enumerate(c['cut']):
                self.assertEqual(bool(c['contacts']), cut['seconds'] is not None)
                candidates = paths([e for e in surface if e['id']!='s_road'] +
                                   c['histories']['working']['edges'], experiment.QUERIES[i*3])
                self.assertEqual(cut['seconds'], min((v for v,_ in candidates), default=None))

    def test_matched_intervention_retry_and_reload(self):
        for case in self.cases:
            if case['rejection']:
                continue
            c = json.loads(inputs.canonical(case))
            self.assertEqual(c,case)
            phases = c['phases']
            self.assertEqual(phases['working']['answers'], phases['cleared']['answers'])
            self.assertEqual(phases['blocked']['events'][-1]['at_s'],20)
            self.assertEqual(phases['cleared']['events'][-1]['at_s'],20)
            for d in (0,3):
                original, blocked, cleared, report = (phases[k]['answers'] for k in
                                                       ('untouched','blocked','cleared','reported'))
                self.assertEqual(blocked[d]['chosen'], original[d]['chosen'])
                self.assertEqual(cleared[d+1]['chosen'], original[d+1]['chosen'])
                self.assertEqual(cleared[d+2]['chosen'], original[d+2]['chosen'])
                self.assertEqual(report[d+2]['chosen'], cleared[d]['chosen'])
            part = c['histories']['abandoned']
            if part['block']:
                events = phases['reported']['events']
                args = (c['surface'],part,events+events[:1],experiment.QUERIES)
                self.assertEqual(travel.compare(*args),phases['reported']['answers'])
                # A world change with no observation must not grant anyone the route.
                alone = travel.compare(c['surface'],part,events[:1],experiment.QUERIES)
                self.assertEqual([r['chosen'] for r in alone],
                                 [r['chosen'] for r in phases['untouched']['answers']])
                self.assertTrue(all(not r['known_open'] for r in alone))

    def test_controls(self):
        w = inputs.example()['worked']
        s,h = w['surface'],w['histories']
        phases,cut = experiment.comparison(s,h)
        self.assertEqual([r['seconds'] for r in cut], [150,150])
        self.assertEqual(phases['cleared']['answers'][:3], w['after_three_events'])
        self.assertEqual(phases['blocked']['answers'][0]['chosen']['seconds'],360)
        for kind in ('working','abandoned'):
            h[kind]['edges'][0]['seconds']['foot'] = [500,501]
        phases,cut = experiment.comparison(s,h)
        self.assertEqual([r['seconds'] for r in cut], [585,586])
        self.assertEqual(phases['cleared']['answers'][0]['chosen']['seconds'],360)
        s['edges'] = s['edges'][1:]
        phases,_ = experiment.comparison(s,h)
        self.assertIsNone(phases['blocked']['answers'][0]['chosen']['seconds'])
        self.assertEqual(phases['cleared']['answers'][0]['chosen']['seconds'],585)
        self.assertIsNone(phases['cleared']['answers'][1]['chosen']['seconds'])

    def test_atlas_data_and_gates(self):
        for seed in (9,42,67):
            site = inputs.make_site(seed)
            self.assertEqual(experiment.evaluate(site), self.cases[seed])
            data = experiment.map_data(site)
            self.assertEqual(data['clay'], site['clay'])
            pixels = struct.iter_unpack('<HB',base64.b64decode(data['pixels']))
            bed, water = zip(*pixels)
            self.assertEqual([z+data['min_cm'] for z in bed],site['terrain']['bed_cm'])
            self.assertEqual(list(water),site['terrain']['water'])
        with self.assertRaises(ValueError):
            experiment.comparison(self.cases[42]['surface'],self.cases[3]['histories'])


if __name__=='__main__':
    unittest.main()
