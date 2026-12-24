"""ENV1a physical checks. No surface, travel or atlas calls."""
from collections import Counter, defaultdict
import json
import sys
import unittest

import geometry
import pairs

DETAILS = '--details' in sys.argv


def drives(west, east):
    return {'crews': {'west': {'path': west}, 'east': {'path': east}}}


def steps(path):
    return {frozenset((tuple(a), tuple(b))) for a, b in zip(path, path[1:])}


def graph_routes(working):
    """Walk the generator's named edges, reversing full polylines as needed."""
    links = defaultdict(list)
    for edge in working['edges']:
        links[edge['a']].append((edge['b'], edge['path']))
        links[edge['b']].append((edge['a'], edge['path'][::-1]))

    def visit(node, used):
        if node == 'east':
            yield [working['nodes'][node]]
            return
        for dest, leg in links[node]:
            if dest not in used:
                for rest in visit(dest, used | {dest}):
                    yield leg[:-1] + rest

    # Two edges can describe the same physical step in opposite directions.
    paths = {tuple(map(tuple, p)) for p in visit('west', {'west'})}
    return [[list(s) for s in p] for p in sorted(paths, key=lambda p: (len(p), p))]


def bends(path):
    # The middle of three successive cardinal stations is a bend exactly
    # when its neighbors differ on both horizontal axes.
    return [b for a, b, c in zip(path, path[1:], path[2:])
            if a[0] != c[0] and a[1] != c[1]]


class Geometry(unittest.TestCase):
    def test_shared_examples(self):
        first, second, _ = pairs.example()['cases']
        west = [[20,30,0], [30,30,0], [40,30,0]]
        east = [[60,30,0], [50,30,0], [40,30,0]]
        self.assertEqual(geometry.measure(drives(west, east)), first['aligned']['geometry'])
        moved = [[60,40,0], [50,40,0], [40,40,0], [40,30,0]]
        self.assertEqual(geometry.measure(drives(west + [[40,20,0]], moved)),
                         first['shifted']['geometry'])
        self.assertEqual(geometry.measure(drives(west[:2], east[:2])),
                         second['aligned']['geometry'])

    def test_height_miss_and_blind_order(self):
        west = [[0,0,0], [10,0,10], [10,10,20]]
        east = [[20,0,0], [10,0,11], [10,-10,20]]
        self.assertEqual(geometry.measure(drives(west, east)),
                         dict(contacts=[], through=[], turns=[], blind=[west, east],
                              blind_turns=[west[1], east[1]]))
        self.assertEqual(geometry.measure(drives(west[:1], east))['blind'], [east])
        self.assertEqual(geometry.measure(drives(west[:1], east[:1]))['blind'], [])

    def test_exchange(self):
        line = [[0,0,20], [10,0,10], [20,0,10], [30,0,20]]
        result = geometry.measure(drives(line[:3], line[:0:-1]))
        self.assertEqual(result, dict(contacts=line[1:3], through=line, turns=[],
                                      blind=[], blind_turns=[]))

    def test_east_continues_straight_then_turns(self):
        west = [[0,0,0], [10,0,0], [20,0,0], [20,10,0]]
        east = [[40,10,0], [30,10,0], [20,10,0], [10,10,0], [10,20,0]]
        result = geometry.measure(drives(west, east))
        self.assertEqual(result['through'], west + east[1::-1])
        self.assertEqual(result['turns'], west[2:])
        self.assertEqual(result['blind'], [east[2:]])
        self.assertEqual(result['blind_turns'], [east[3]])

    def test_alternatives_are_not_blind(self):
        # Two contacts with two equal-length routes around a pillar.
        w, a, b, e = [[x,10,0] for x in (0,10,30,40)]
        north = [a, [10,0,0], [20,0,0], [30,0,0], b]
        south = [a, [10,20,0], [20,20,0], [30,20,0], b]
        for left, right, chosen in [(south, north, north), (north, south, north),
                                     (north, [a, [20,10,0], b], [a, [20,10,0], b])]:
            result = geometry.measure(drives([w] + left, [e] + right[::-1]))
            self.assertEqual(result['contacts'], [a, b])
            self.assertEqual(result['through'], [w] + chosen + [e])
            self.assertEqual(result['blind'], [])
            self.assertEqual(result['blind_turns'], [])

    def audit(self, site, working):
        before = pairs.inputs.canonical(working)
        result = geometry.measure(working)
        self.assertEqual(pairs.inputs.canonical(working), before)
        self.assertEqual(result, geometry.measure(json.loads(before)))
        self.assertEqual(result, json.loads(pairs.inputs.canonical(result)))
        west, east = [working['crews'][side]['path'] for side in ('west', 'east')]
        self.assertEqual(result['contacts'], sorted(p for p in west if p in east))
        paths = graph_routes(working)
        self.assertEqual(bool(paths), bool(result['contacts']))
        self.assertEqual(result['through'], paths[0] if paths else [])
        self.assertEqual(result['turns'], bends(result['through']))
        if paths:
            self.assertEqual(paths[0][0], site['nodes']['west'])
            self.assertEqual(paths[0][-1], site['nodes']['east'])
            self.assertEqual(len(paths[0]), len(set(map(tuple, paths[0]))))

        # Independently partition each crew's actual steps, including its
        # incoming step when checking a departure at the junction.
        used = set().union(*(steps(path) for path in paths))
        blind, turns = [], []
        for drive in (west, east):
            unused = steps(drive) - used
            if unused:
                start = len(drive)-1-len(unused)
                self.assertEqual(steps(drive[start:]), unused)
                blind.append(drive[start:])
                turns.extend(bends(drive[max(0, start-1):]))
        self.assertEqual(result['blind'], blind)
        self.assertEqual(result['blind_turns'], turns)
        # A station exchange duplicates one dug step but never creates
        # another physical step or a second through route.
        if len(paths) <= 1:
            physical = steps(west) | steps(east)
            measured = [result['through'], *blind]
            self.assertEqual(set().union(*(steps(p) for p in measured)), physical)
            self.assertEqual(sum(len(p)-1 for p in measured if p), len(physical))
        return result, len(paths)

    def test_full_sample(self):
        accepted = {'aligned': {}, 'shifted': {}}
        rejected = {'aligned': [], 'shifted': []}
        alternatives = []
        for pair in pairs.iter_pairs():
            seed = pair['seed']
            for arm, records in accepted.items():
                site = pair[arm]
                if site is None:
                    continue
                if site['rejection'] is not None:
                    rejected[arm].append(seed)
                    continue
                working = pairs.baseline.workings.generate(site, pairs.BUILD)['working']
                result, n = self.audit(site, working)
                records[seed] = result
                if n > 1:
                    alternatives.append((seed, arm, n))
                if arm == 'shifted' and n:
                    self.assertTrue(result['turns'])
                if DETAILS:
                    print(seed, arm, pairs.inputs.canonical(result))

        self.assertEqual(rejected, {'aligned': [9,44,57,58], 'shifted': [24,33,37,70,77]})
        aligned, shifted = accepted.values()
        self.assertEqual((len(aligned), len(shifted)), (96, 91))
        self.assertEqual(set(shifted), set(aligned) - set(rejected['shifted']))
        original = [s for s, g in aligned.items() if g['through']]
        self.assertEqual(len(original), 44)
        for seed in original:
            self.assertEqual(len(aligned[seed]['through']), 17)
            self.assertEqual(aligned[seed]['turns'], [])
        self.assertEqual([s for s in original if aligned[s]['blind_turns']], [17,65,78,87])

        changes = {'retained': [], 'lost': [], 'gained': [], 'neither': []}
        for seed, after in shifted.items():
            before = aligned[seed]
            if before['through']:
                label = 'retained' if after['through'] else 'lost'
            else:
                label = 'gained' if after['through'] else 'neither'
            changes[label].append(seed)
        print('Original contacts', original)
        print('Rejections', rejected, 'alternative crossings', alternatives)
        for label, seeds in changes.items():
            print(label, len(seeds), seeds)
        for arm, records in accepted.items():
            joined = [records[s] for s in shifted if records[s]['through']]
            print(arm, 'multiple contacts', [s for s, g in records.items() if len(g['contacts']) > 1])
            print(arm, 'paired crossings by turn count', dict(Counter(len(g['turns']) for g in joined)),
                  'blind tails', sum(len(g['blind']) for g in joined),
                  'bent tails by seed', [s for s in shifted if records[s]['through'] and records[s]['blind_turns']],
                  'separate blind drives', sum(len(records[s]['blind']) for s in shifted if not records[s]['through']))


if __name__ == '__main__':
    if DETAILS:
        sys.argv.remove('--details')
    unittest.main()
