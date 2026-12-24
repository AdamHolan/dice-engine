"""Audit both native policies on identical terrain and replay the recorded evidence."""
import json
from pathlib import Path
import sys
import unittest

import compare
from pairs import baseline

BUILD = Path(sys.argv.pop(1))


class Comparison(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = json.loads((BUILD/'env1b/results.json').read_text())

    def test_same_world_and_score(self):
        for name in ('landscape.so','env1_surface.so','population.so'):
            self.assertEqual((BUILD/name).read_bytes(), (BUILD/'env1b'/name).read_bytes())
        a, b = (self.data[k]['evidence'] for k in ('control','zero'))
        self.assertEqual(len(a), 100)
        for left, right in zip(a,b,strict=True):
            self.assertEqual(left.keys(), right.keys())
            for key in left:
                for field in ('site','terrain','surface','rejection','clay_cm'):
                    self.assertEqual(left[key].get(field), right[key].get(field))
                if left[key]['rejection']:
                    continue
                for side, penalty in [(left,2000),(right,0)]:
                    crews = side[key]['histories']['working']['crews']
                    for crew in crews.values():
                        path = crew['path']
                        self.assertLessEqual(crew['length_cm'],11000)
                        self.assertEqual(len(path)-1,len(crew['scores']))
                        last = None
                        for i, (score, clay) in enumerate(zip(crew['scores'],crew['yield_index'], strict=True)):
                            x,y,z = path[i]
                            u,v,w = path[i+1]
                            heading = u-x,v-y
                            self.assertEqual(abs(u-x)+abs(v-y),10)
                            self.assertLessEqual(abs(w-z),60)
                            self.assertEqual(score, clay - (penalty if i and last!=heading else 0))
                            last = heading

    def test_replay_and_paths(self):
        for record in self.data['zero']['evidence']:
            for case in record.values():
                if case['rejection']:
                    continue
                for phase in case['phases'].values():
                    self.assertEqual(baseline.travel.compare(case['surface'],
                        case['histories'][phase['history']],phase['events']*2,
                        self.data['queries'],BUILD),phase['answers'])
                working = case['histories']['working']
                g = compare.env.geometry.measure(working)
                self.assertEqual(g['contacts'],case['contacts'])
                for direction, cut in enumerate(case['cut']):
                    path = []
                    edges = {e['id']:e for e in working['edges']}
                    node = 'east' if direction else 'west'
                    for leg in cut['legs']:
                        if leg in edges:
                            edge = edges[leg]
                            rev = node == edge['b']
                            self.assertEqual(node,edge['b' if rev else 'a'])
                            node = edge['a' if rev else 'b']
                            pts = edge['path'][::-1] if rev else edge['path']
                            path.extend(pts[1:] if path else pts)
                    self.assertEqual(path[::-1] if direction else path, g['through'])

    def test_transitions(self):
        for name, initial, final, gains, misses in [
                ('aligned',40,3,[22,60],0),('shifted',8,2,[60,95],29)]:
            a, b = self.data['control'], self.data['zero']
            self.assertEqual(a['summary']['paired'],91)
            self.assertEqual(b['summary']['paired'],91)
            self.assertEqual(a['summary'][name]['connected'],initial)
            self.assertEqual(b['summary'][name]['connected'],final)
            self.assertEqual(b['drives'][name]['median_inward_m'],40)
            diff = self.data['changes'][name]
            self.assertEqual(diff['contact']['gained'], gains)
            self.assertEqual(len(diff['parallel']['lost']),misses)
            self.assertFalse(diff['parallel']['retained'] or diff['parallel']['gained'])
            for d in ('outbound','return'):
                self.assertEqual(diff[d]['gained'], gains)
                self.assertEqual(b['summary'][d][name]['faster'],final)
        self.assertEqual(len(self.data['zero']['cases'][60]['shifted']['geometry']['turns']),6)

    def test_display_inputs(self):
        page = (BUILD/'env1b/atlas.html').read_text()
        data = json.loads(page.split('<script id="data" type="application/json">')[1].split('</script>')[0])
        self.assertEqual(data['cases'],self.data['control']['cases'])
        self.assertEqual(data['free'],self.data['zero']['cases'])
        self.assertEqual(len(data['maps']),100)


if __name__ == '__main__':
    unittest.main()
