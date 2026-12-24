"""Cross-check displayed trips against actual stations and replayable ENV1 legs."""
import json
import unittest

import experiment
import pairs


class Integrated(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        results, html = experiment.generate()
        cls.data = json.loads(pairs.inputs.canonical(results))
        cls.display = json.loads(html.split('<script id="data" type="application/json">')[1]
                                 .split('</script>')[0])

    def test_display(self):
        self.assertEqual(self.display['cases'], self.data['cases'])
        self.assertFalse(self.display['synthetic'])
        self.assertEqual(self.display['demo'], 42)
        self.assertEqual([c['seed'] for c in self.display['cases']], list(range(100)))
        self.assertEqual(len(self.display['maps']), 100)
        self.assertEqual(len(self.data['evidence']), 100)
        for seed, row in enumerate(self.display['cases']):
            g = self.display['maps'][seed]
            self.assertEqual((g['cols'], g['rows'], g['step_m']), (161,129,10))
            for key in experiment.ARMS:
                ev = self.data['evidence'][seed].get(key)
                view = row[key]
                if ev is None:
                    self.assertIsNone(view)
                    continue
                self.assertEqual((ev['site'],ev['seed'],ev['rejection']),
                                 (view['site'],seed,view['rejection']))
                if ev['rejection']:
                    self.assertNotIn('geometry', view)
                    continue
                self.assertEqual(ev['surface']['nodes'], view['nodes'])
                self.assertEqual({e['id']: e['path'] for e in ev['surface']['edges']},
                                 view['tracks'])

    def test_control_and_pairs(self):
        summary = self.data['summary']
        old = pairs.baseline.summarize([r['aligned'] for r in self.data['evidence']])
        self.assertEqual((old['eligible'],old['joined'],len(old['straight'])), (96,44,44))
        self.assertEqual(summary['aligned']['rejected'], [9,44,57,58])
        self.assertEqual(summary['shifted']['rejected'], [24,33,37,70,77])
        self.assertEqual((summary['total'],summary['paired']), (100,91))
        self.assertEqual(summary['changed_links'], {'s_east':91,'s_road':32})
        self.assertEqual(summary['aligned']['turn_counts'], {'0':40})
        self.assertEqual(summary['shifted']['turn_counts'], {'2':8})
        self.assertEqual([summary[k]['blind_tails'] for k in experiment.ARMS], [4,7])
        self.assertEqual(summary['contacts']['gained'], [22,86])
        self.assertEqual(summary['contacts']['retained'], [21,25,43,52,73,88])
        parallel = []
        for seed in summary['contacts']['lost']:
            crews = self.data['evidence'][seed]['shifted']['histories']['working']['crews']
            west, east = (crews[k]['path'] for k in ('west','east'))
            if all(len({p[1] for p in drive}) == 1 for drive in (west,east)):
                self.assertEqual(abs(west[0][1]-east[0][1]),10)
                self.assertGreaterEqual(west[-1][0], east[-1][0])
                parallel.append(seed)
        self.assertEqual((len(summary['contacts']['lost']),len(parallel)), (34,22))
        for d in ('outbound','return'):
            self.assertEqual(summary[d]['benefit']['gained'], [22,86])
            self.assertEqual(summary[d]['benefit']['retained'], [21,43,52,73,88])
            self.assertEqual(len(summary[d]['benefit']['lost']),33)
            self.assertEqual(summary[d]['aligned'], dict(faster=34,opened=4,unchanged=49,unreachable=4))
            self.assertEqual(summary[d]['shifted'], dict(faster=6,opened=1,unchanged=77,unreachable=7))

    def test_through_paths_and_trips(self):
        for row, evidence in zip(self.data['cases'], self.data['evidence'], strict=True):
            for name, case in evidence.items():
                if case['rejection']:
                    continue
                view = row[name]
                geo = view['geometry']
                self.assertEqual(geo['contacts'], case['contacts'])
                working = case['histories']['working']
                edges = {e['id']: e for e in case['surface']['edges'] + working['edges']}
                for i, direction in enumerate(('outbound','return')):
                    cut = case['cut'][i]
                    trip = view['journeys'][direction]
                    self.assertEqual(trip['cut_s'], cut['seconds'])
                    if cut['seconds'] is None:
                        self.assertFalse(geo['through'] and 's_west' in edges and 's_east' in edges)
                        continue
                    point, end = ('pit','yard') if i else ('yard','pit')
                    path, cost = [], 0
                    for key in cut['legs']:
                        edge = edges[key]
                        reverse = point == edge['b']
                        self.assertEqual(point, edge['b' if reverse else 'a'])
                        point = edge['a' if reverse else 'b']
                        cost += edge['seconds']['foot'][int(reverse)]
                        if key.startswith('b_'):
                            segment = edge['path'][::-1] if reverse else edge['path']
                            if path:
                                self.assertEqual(path[-1], segment[0])
                            path.extend(segment[1:] if path else segment)
                    self.assertEqual((point,cost), (end,cut['seconds']))
                    self.assertEqual(path[::-1] if i else path, geo['through'])

    def test_replay(self):
        for evidence in self.data['evidence']:
            for case in evidence.values():
                if case['rejection']:
                    continue
                for phase in case['phases'].values():
                    result = pairs.baseline.travel.compare(
                        case['surface'], case['histories'][phase['history']],
                        phase['events'] * 2, self.data['queries'])
                    self.assertEqual(result, phase['answers'])


if __name__ == '__main__':
    unittest.main()
