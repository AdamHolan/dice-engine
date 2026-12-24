"""Audit retained sites, exact compile-time cost, trips and plotted values."""
import json
from pathlib import Path
import sys
import unittest

import sweep

BUILD = Path(sys.argv.pop(1))


class Sweep(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = json.loads((BUILD/'env1c/results.json').read_text())
        cls.runs = cls.data['runs']

    def test_endpoints(self):
        self.assertEqual(list(range(0, 2001, 250)), self.data['costs'])
        control = json.loads((BUILD/'env1b/results.json').read_text())
        for label, cost in control['costs'].items():
            run = self.runs[str(cost)]
            for k in ('cases','evidence'):
                self.assertTrue(control[label][k] == run[k], (label,k))

    def test_policy_isolation(self):
        for cost, run in self.runs.items():
            count = 0
            for a, b in zip(self.runs['2000']['evidence'],run['evidence'],strict=True):
                self.assertEqual(a.keys(), b.keys())
                for name, case in b.items():
                    for field in ('site','terrain','surface','clay_cm','rejection'):
                        self.assertEqual(a[name].get(field),case.get(field))
                    if case['rejection']:
                        continue
                    count += 1
                    for crew in case['histories']['working']['crews'].values():
                        path = crew['path']
                        self.assertLessEqual(crew['length_cm'],11000)
                        self.assertEqual(len(path)-1,len(crew['scores']))
                        for i,score in enumerate(crew['scores']):
                            bent = i and all(path[i-1][j]!=path[i+1][j] for j in (0,1))
                            self.assertEqual(score,crew['yield_index'][i]-(int(cost) if bent else 0))
                            self.assertGreater(score,0)
            self.assertEqual(count,187)

    def test_useful_shapes_and_replay(self):
        for run in self.runs.values():
            for name in sweep.env.ARMS:
                useful, detours = [], []
                for row,e in zip(run['cases'],run['evidence'],strict=True):
                    if row['changed_links'] is None:
                        continue
                    case = e[name]
                    old = case['histories']['abandoned']
                    for key in ('blocked','cleared','reported'):
                        phase = case['phases'][key]
                        self.assertEqual(phase['answers'],sweep.baseline.travel.compare(
                            case['surface'],old,phase['events']*2,self.data['queries'],BUILD))
                    for index in (0,3):
                        before,after = [case['phases'][k]['answers'][index]['chosen']['seconds']
                                        for k in ('blocked','cleared')]
                        helps = after is not None and (before is None or before > after)
                        if index==0 and helps:
                            useful.append(row['seed'])
                            path = row[name]['geometry']['through']
                            self.assertTrue(path)
                            if len(path) > (17 if name=='aligned' else 18):
                                detours.append(row['seed'])
                        self.assertEqual(helps,row['seed'] in useful)
                self.assertEqual(len(run['cases']),100)
                self.assertEqual(run['summary']['paired'],91)
                self.assertEqual(run['summary'][name]['useful'],useful)
                self.assertEqual(run['summary'][name]['detour'],detours)

    def test_chart(self):
        page = (BUILD/'env1c/atlas.html').read_text()
        d = json.loads(page.split('<script id="data" type="application/json">')[1].split('</script>')[0])
        self.assertEqual([r['cost'] for r in d['sweep']], self.data['costs'])
        for r in d['sweep']:
            run = self.runs[str(r['cost'])]
            self.assertTrue(r['cases']==run['cases'])
            for name in sweep.env.ARMS:
                for metric,v in r['metrics'][name].items():
                    x = run['summary'][name][metric]
                    self.assertEqual(v,len(x) if isinstance(x,list) else x)
        counts = [sum(r['metrics'][name]['detour'] for name in sweep.env.ARMS) for r in d['sweep']]
        self.assertEqual(counts,[3,3,4,8,8,4,1,1,0])


if __name__ == '__main__':
    unittest.main()
