"""Run after make build/population.so. Only SETUP fixtures are required."""
import json
import unittest

import inputs
import travel


ROAD = dict(seconds=360, legs=['s_road'])
CUT = dict(seconds=150, legs=['s_west', 'b_cut', 's_east'])
UNREACHABLE = dict(seconds=None, legs=[])


class Travel(unittest.TestCase):
    def setUp(self):
        self.data = inputs.example()['worked']
        self.surface = self.data['surface']
        self.part = self.data['histories']['abandoned']
        self.edge = self.part['edges'][0]
        self.events = self.data['events']
        self.queries = self.data['queries']
        self.reverse = [dict(q, start='pit', end='yard') for q in self.queries]

    def compare(self, events, queries=None):
        return travel.compare(self.surface, self.part, events,
                              self.queries if queries is None else queries)

    def test_stages_in_both_directions(self):
        for queries in (self.queries, self.reverse):
            fast = CUT if queries is self.queries else dict(seconds=150, legs=CUT['legs'][::-1])
            self.assertEqual(self.compare([], queries),
                             [dict(possible=ROAD, chosen=ROAD, known_open=[])] * 3)
            clear = self.compare(self.events[:1], queries)
            self.assertEqual([r['possible'] for r in clear], [fast, ROAD, fast])
            self.assertEqual([r['chosen'] for r in clear], [ROAD]*3)
            self.assertTrue(all(not r['known_open'] for r in clear))
            expected = self.data['after_three_events']
            if queries is self.reverse:
                expected = json.loads(inputs.canonical(expected))
                for row in expected:
                    for key in ('possible', 'chosen'):
                        row[key]['legs'].reverse()
            self.assertEqual(self.compare(self.events[:3], queries), expected)
            final = self.compare(self.events, queries)
            self.assertEqual(final[:2], expected[:2])
            self.assertEqual(final[2], final[0])
            self.assertEqual(ROAD['seconds'] - final[2]['chosen']['seconds'], 210)

    def test_matched_control_at_report_time(self):
        control = self.events[1:]
        self.assertEqual(control[-1]['at_s'], self.events[-1]['at_s'])
        queries = self.queries + self.reverse
        self.assertEqual(self.compare(control, queries),
                         [dict(possible=ROAD, chosen=ROAD, known_open=[])] * 6)
        self.assertEqual([r['chosen']['seconds'] for r in self.compare(self.events, queries)],
                         [150, 360, 150] * 2)

    def test_json_reload_retry_and_input_isolation(self):
        args = dict(surface=self.surface, underground=self.part, events=self.events,
                    queries=self.queries + self.reverse)
        saved = inputs.canonical(args)
        expected = travel.compare(**args)
        self.assertEqual(inputs.canonical(args), saved)
        fresh = json.loads(saved)
        self.assertEqual(travel.compare(**fresh), expected)
        fresh['events'] += [dict(reversed(list(e.items()))) for e in self.events]
        self.assertEqual(travel.compare(**fresh), expected)
        for patch in (dict(at_s=21), dict(actor='other'), dict(at_s=11.0)):
            with self.assertRaisesRegex(ValueError, 'conflicting retry'):
                self.compare(self.events + [dict(self.events[1], **patch)])
        # Nothing from the first history survives in a fresh comparison.
        self.assertEqual(self.compare([])[0]['possible'], ROAD)

    def test_same_time_and_stale_reports(self):
        clear, seen, _, report = [dict(e, at_s=10) for e in self.events]
        old = [seen, clear, seen, report]
        rows = self.compare(old)
        self.assertEqual(rows[2], dict(possible=CUT, chosen=ROAD, known_open=[]))
        self.assertEqual(rows[0], rows[2])
        self.assertEqual(self.compare([clear, seen, report])[2]['chosen'], CUT)
        # First-hand knowledge survives a later relay of a blocked observation.
        visit = dict(seen, id='visit', actor='resident')
        self.assertEqual(self.compare([seen, clear, visit, report])[2]['chosen'], CUT)
        with self.assertRaisesRegex(ValueError, 'lacks evidence'):
            self.compare([clear, report, seen])

    def test_partial_and_relayed_evidence(self):
        # Split the shared passage at its intermediate point, keeping geometry.
        mid = self.edge['path'][1]
        self.part['nodes']['b_mid'] = mid
        second = dict(self.edge, id='b_branch', a='b_mid', path=self.edge['path'][1:])
        self.edge.update(b='b_mid', path=self.edge['path'][:2])
        self.part['edges'].append(second)
        clear, seen, _, report = self.events
        events = [clear, dict(seen, edges=['b_cut', 'b_branch']), report]
        walker, _, resident = self.compare(events)
        self.assertEqual(walker['known_open'], ['b_branch', 'b_cut'])
        self.assertEqual(walker['chosen'], dict(seconds=215, legs=[
            's_west', 'b_cut', 'b_branch', 's_east']))
        self.assertEqual(resident['possible'], walker['chosen'])
        self.assertEqual(resident['chosen'], ROAD)
        self.assertEqual(resident['known_open'], ['b_cut'])
        relay = dict(report, id='relay', actor='driver')
        relay['from'] = 'resident'
        self.assertEqual(self.compare(events + [relay])[1]['known_open'], ['b_cut'])
        with self.assertRaisesRegex(ValueError, 'lacks evidence'):
            self.compare(events + [dict(relay, edges=['b_cut', 'b_branch'])])

    def test_disconnected_and_zero_length(self):
        self.surface['edges'].pop(0)
        self.edge['seconds']['foot'] = [65, None]
        queries = self.queries + self.reverse + [dict(self.queries[0], end='yard')]
        rows = self.compare(self.events[:3], queries)
        self.assertEqual(rows[0]['chosen'], CUT)
        self.assertEqual(rows[2], dict(possible=CUT, chosen=UNREACHABLE, known_open=[]))
        for i in (1, 3, 4, 5):
            self.assertEqual(rows[i]['possible'], UNREACHABLE)
            self.assertEqual(rows[i]['chosen'], UNREACHABLE)
        self.assertEqual(rows[-1]['chosen'], dict(seconds=0, legs=[]))

    def test_distinct_nodes_at_same_position(self):
        self.part['nodes']['b_blind'] = self.part['nodes']['east']
        self.edge['b'] = 'b_blind'
        self.assertEqual(self.compare(self.events)[0]['possible'], ROAD)
        query = dict(self.queries[0], end='b_blind')
        self.assertEqual(self.compare(self.events, [query])[0]['chosen'],
                         dict(seconds=110, legs=['s_west', 'b_cut']))

    def test_asymmetric_slower_and_tied_paths(self):
        self.edge['seconds']['foot'] = [300, 66]
        rows = self.compare(self.events, self.queries + self.reverse)
        self.assertEqual(rows[0], dict(possible=ROAD, chosen=ROAD, known_open=['b_cut']))
        self.assertEqual(rows[3]['chosen'], dict(seconds=151, legs=CUT['legs'][::-1]))
        self.edge['seconds']['foot'][0] = 275
        road = self.surface['edges'][0]
        other = dict(road, id='s_alternate', seconds=dict(foot=[360, 500], cart=[400, 200]))
        self.surface['edges'].append(other)
        for _ in range(2):
            rows = self.compare(self.events, self.queries + self.reverse)
            self.assertEqual(rows[0]['chosen'], dict(seconds=360, legs=['s_alternate']))
            self.assertEqual(rows[1]['chosen'], ROAD)
            self.assertEqual(rows[4]['chosen'], dict(seconds=200, legs=['s_alternate']))
            self.surface['edges'].reverse()

    def test_histories_and_invalid_references(self):
        for kind, route in [('untouched', ROAD), ('working', CUT)]:
            self.part = self.data['histories'][kind]
            self.assertEqual(self.compare([])[0], dict(possible=route, chosen=ROAD, known_open=[]))
            with self.assertRaises(ValueError):
                self.compare(self.events)
        self.part = self.data['histories']['abandoned']
        clear, seen, _, report = self.events
        for events in ([seen, clear], [dict(clear, at_s=-1)], [dict(clear, at_s=True)],
                       [dict(clear, block='elsewhere')], [dict(seen, edges=['missing'])],
                       [dict(seen, edges=['s_road'])], [dict(seen, kind='guess')],
                       [seen, dict(report, **{'from': 'other'})]):
            with self.subTest(events=events), self.assertRaises(ValueError):
                self.compare(events)
        for patch in (dict(mode='flight'), dict(start='missing'), dict(end='missing'), dict(actor='')):
            with self.assertRaises(ValueError):
                self.compare([], [dict(self.queries[0], **patch)])
        for patch in (dict(site='other'), dict(nodes=dict(self.part['nodes'], west=[1, 1, 1])),
                      dict(edges=[dict(self.edge, width_cm=60)])):
            with self.assertRaises(ValueError):
                travel.compare(self.surface, dict(self.part, **patch), [], self.queries)

    def test_native_limits(self):
        self.surface['edges'].pop(0)
        self.edge['seconds']['foot'] = [86400, 86400]
        for i in range(508):
            self.part['nodes'][f'b_{i}'] = [i, 0, 0]
        self.assertEqual(self.compare(self.events)[0]['chosen']['seconds'], 86485)
        self.part['nodes']['b_extra'] = [0, 0, 0]
        with self.assertRaisesRegex(ValueError, '512'):
            self.compare([])


if __name__ == '__main__':
    unittest.main()
