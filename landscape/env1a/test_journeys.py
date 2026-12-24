"""Run directly with -B after building the ENV1 libraries in this copy."""
from collections import Counter
from copy import deepcopy
import json
from statistics import median
import unittest

import journeys
import pairs

env1 = pairs.baseline


def evaluate_example(arm, staging='main', missing=None, road_foot=(130, 136)):
    """Reconstruct the hand-priced links in the contract and run the real solver."""
    def edge(key, a, b, path, foot, cart=None):
        return dict(id=key, a=a, b=b, path=path, width_cm=130 if cart is None else 240,
                    seconds=dict(foot=foot, cart=cart or [None, None]))

    tracks = arm['tracks']
    shifted = arm['nodes']['east'][1] != arm['nodes']['west'][1]
    prices = {'s_road': ('yard', 'pit', list(road_foot), [170, 176]),
              's_west': ('yard', 'west', [20, 22], [30, 32]),
              's_east': ('east', 'pit', [40, 42] if shifted else [30, 32], [50, 52])}
    edges = []
    for key, path in tracks.items():
        if key != missing:
            a, b, foot, cart = prices[key]
            edges.append(edge(key, a, b, path, foot, cart))
    surface = dict(site=arm['site'], kind='surface', nodes=arm['nodes'],
                   edges=edges, reasons=[], block=None)
    nodes = {k: arm['nodes'][k] for k in ('west', 'east')}
    geometry = arm['geometry']
    drives = []
    if geometry['through']:
        nodes['b_turn'] = geometry['contacts'][0]
        path = geometry['through']
        drives.append(edge('b_main', 'west', 'b_turn', path[:3], [20, 20]))
        drives.append(edge('b_end', 'b_turn', 'east', path[2:], [30, 30] if shifted else [20, 20]))
    for i, path in enumerate(geometry['blind']):
        start = 'b_turn' if geometry['through'] else ('west', 'east')[i]
        tip = f'b_tip{i}'
        nodes[tip] = path[-1]
        drives.append(edge(f'b_tail{i}', start, tip, path, [20, 20]))
    work = dict(site=arm['site'], kind='working', nodes=nodes, edges=drives,
                stops={'west': 'test', 'east': 'test'}, block=None, reasons=[])
    block = None
    if geometry['through'] and staging:
        block = dict(id='staging', edge='b_' + staging, index=1)
    histories = dict(working=work, abandoned=dict(work, kind='abandoned', block=block),
                     untouched=dict(work, kind='untouched', edges=[]))
    phases, cut = env1.comparison(surface, histories)
    changes = []
    for i in (0, 3):
        x, y = [phases[k]['answers'][i]['possible']['seconds'] for k in ('blocked', 'cleared')]
        changes.append(dict(effect=env1.outcome(x, y), saving=None if None in (x, y) else x-y))
    return dict(surface=surface, histories=histories, phases=phases, cut=cut, comparison=changes)


class Controls(unittest.TestCase):
    def test_hand_prices_and_unreachable(self):
        example, disconnected, _ = pairs.example()['cases']
        for arm in (example['aligned'], example['shifted'], disconnected['aligned']):
            case = evaluate_example(arm)
            original = deepcopy(case)
            result = journeys.measure(case)
            self.assertEqual(result, arm['journeys'])
            if result['staging']:
                result['staging'].clear()
            self.assertEqual(case, original)
        self.assertEqual(journeys.changed_links(evaluate_example(example['aligned']),
                                                evaluate_example(example['shifted'])),
                         example['changed_links'])

    def test_staging_off_route_or_absent(self):
        arm = pairs.example()['cases'][0]['shifted']
        for staging, point in [(None, None), ('tail0', [40, 20, 0])]:
            result = journeys.measure(evaluate_example(arm, staging))
            self.assertEqual(result['staging'], point)
            for key, cost in [('outbound', 110), ('return', 114)]:
                trip = result[key]
                self.assertEqual((trip['effect'], trip['saving_s']), ('unchanged', 0))
                self.assertEqual(trip['walker'], [['cut', cost]]*3)
                self.assertEqual(trip['resident'], arm['journeys'][key]['resident'])

    def test_approach_missing_despite_gallery(self):
        case = evaluate_example(pairs.example()['cases'][0]['aligned'], missing='s_east')
        for key in journeys.DIRECTIONS:
            trip = journeys.measure(case)[key]
            self.assertEqual((trip['effect'], trip['saving_s'], trip['cut_s']),
                             ('unchanged', 0, None))
            self.assertEqual([k for k, _ in trip['walker']], ['road']*3)

    def test_one_way_road_and_tied_return(self):
        arm = pairs.example()['cases'][0]['aligned']
        original = evaluate_example(arm)
        changed = evaluate_example(arm, road_foot=(None, 94))
        self.assertEqual(journeys.changed_links(original, changed), ['s_road'])
        result = journeys.measure(changed)
        out, back = result['outbound'], result['return']
        self.assertEqual((out['effect'], out['saving_s']), ('opened', None))
        self.assertEqual(out['resident'], [None, None, ['cut', 90]])
        self.assertEqual((back['effect'], back['saving_s']), ('unchanged', 0))
        self.assertEqual(back['walker'], [['road', 94]]*3)
        self.assertEqual(back['cut_s'], 94)

    def test_surface_comparison_ignores_metadata_and_order(self):
        case = evaluate_example(pairs.example()['cases'][0]['aligned'])
        changed = deepcopy(case)
        changed['surface'].update(site='other', reasons=['different note'])
        edges = changed['surface']['edges']
        edges.reverse()
        self.assertEqual(journeys.changed_links(case, changed), [])
        east, west, road = edges
        east['width_cm'] += 1
        west['path'].insert(1, [10, 30, 0])
        road['seconds']['cart'][1] = None
        self.assertEqual(journeys.changed_links(case, changed), ['s_east', 's_road', 's_west'])
        changed = deepcopy(case)
        del changed['surface']['edges'][0]
        self.assertEqual(journeys.changed_links(case, changed), ['s_road'])
        self.assertEqual(journeys.changed_links(changed, case), ['s_road'])


def shortest(edges, start, end, mode):
    """Enumerate simple paths independently of ENV1's native routing tables."""
    def paths(node, seen, cost):
        if node == end:
            yield cost
            return
        for edge in edges:
            for i, (a, b) in enumerate((('a', 'b'), ('b', 'a'))):
                step = edge['seconds'][mode][i]
                dest = edge[b]
                if edge[a] == node and step is not None and dest not in seen:
                    yield from paths(dest, seen | {dest}, cost + step)
    return min(paths(start, {start}, 0), default=None)


class Sample(unittest.TestCase):
    def audit(self, case):
        before = pairs.inputs.canonical(case)
        result = journeys.measure(case)
        self.assertEqual(before, pairs.inputs.canonical(case))
        loaded = json.loads(before)
        self.assertEqual(result, journeys.measure(loaded))
        phases = loaded['phases']
        old = loaded['histories']['abandoned']
        block = old['block']
        surface = loaded['surface']['edges']
        galleries = old['edges']
        intact = [e for e in galleries if not block or e['id'] != block['edge']]
        self.assertTrue(all(e['width_cm'] < 200 and e['seconds']['cart'] == [None, None]
                            for e in galleries))
        for phase in ('blocked', 'cleared', 'reported'):
            state = phases[phase]
            events = state['events']
            self.assertEqual(events[-1]['at_s'], 20)
            replay = env1.travel.compare(loaded['surface'], old, events + events,
                                         env1.QUERIES, pairs.BUILD)
            self.assertEqual(replay, state['answers'])
            for q, answer in zip(env1.QUERIES, replay, strict=True):
                visible = [] if q['actor'] == 'resident' and phase != 'reported' else (
                    intact if phase == 'blocked' else galleries)
                self.assertEqual(answer['known_open'], sorted(e['id'] for e in visible))
        self.assertEqual(phases['working']['answers'], phases['cleared']['answers'])

        for key, start, end in [('outbound', 'yard', 'pit'), ('return', 'pit', 'yard')]:
            trip = result[key]
            road = shortest(surface, start, end, 'foot')
            cart = shortest(surface, start, end, 'cart')
            approaches = [e for e in surface if e['id'] != 's_road']
            cut = shortest(approaches + galleries, start, end, 'foot')
            blocked = shortest(surface + intact, start, end, 'foot')
            cleared = shortest(surface + galleries, start, end, 'foot')

            def choice(seconds, surface_time):
                if seconds is None:
                    return None
                return ['road' if seconds == surface_time else 'cut', seconds]

            walker = choice(cleared, road)
            self.assertEqual(trip['cut_s'], cut)
            self.assertEqual(trip['walker'], [choice(blocked, road), walker, walker])
            self.assertEqual(trip['driver'], [choice(cart, cart)]*3)
            self.assertEqual(trip['resident'], [choice(road, road)]*2 + [walker])
            if blocked is None:
                effect, saving = ('unreachable' if cleared is None else 'opened'), None
            else:
                self.assertLessEqual(cleared, blocked)
                effect, saving = ('faster' if cleared < blocked else 'unchanged'), blocked-cleared
            self.assertEqual((trip['effect'], trip['saving_s']), (effect, saving))
        return result

    def test_original_and_paired_outcomes(self):
        counts, savings = {}, {}
        links = Counter()
        roads = Counter()
        rejected, offsets = [], []
        for pair in pairs.iter_pairs():
            seed = pair['seed']
            if pair['aligned']['rejection']:
                rejected.append(seed)
                continue
            aligned = env1.evaluate(pair['aligned'], pairs.BUILD)
            original = self.audit(aligned)
            arms = {'original': original}
            if pair['shifted']['rejection']:
                offsets.append(seed)
            else:
                shifted = env1.evaluate(pair['shifted'], pairs.BUILD)
                arms.update(aligned=original, shifted=self.audit(shifted))
                changed = journeys.changed_links(aligned, shifted)
                a, b = [{e['id']: e for e in c['surface']['edges']} for c in (aligned, shifted)]
                self.assertEqual(changed, sorted(k for k in a.keys() | b.keys() if a.get(k) != b.get(k)))
                links.update(changed)
                if 's_road' in changed:
                    if 's_road' not in a:
                        roads['gained'] += 1
                    elif 's_road' not in b:
                        roads['lost'] += 1
                    elif a['s_road']['seconds'] != b['s_road']['seconds']:
                        roads['cost changed'] += 1
                    else:
                        roads['same costs'] += 1
            for arm, result in arms.items():
                for direction in journeys.DIRECTIONS:
                    trip = result[direction]
                    key = (arm, direction)
                    counts.setdefault(key, Counter())[trip['effect']] += 1
                    if trip['effect'] == 'faster':
                        savings.setdefault(key, []).append(trip['saving_s'])

        self.assertEqual(rejected, [9, 44, 57, 58])
        self.assertEqual(offsets, [24, 33, 37, 70, 77])
        for direction in journeys.DIRECTIONS:
            self.assertEqual(counts['original', direction],
                             dict(faster=37, opened=4, unreachable=4, unchanged=51))
            for arm in ('aligned', 'shifted'):
                self.assertEqual(sum(counts[arm, direction].values()), 91)
        for key, group in counts.items():
            values = savings.get(key, [])
            print(*key, dict(group), 'median saved (s)', median(values) if values else None)
        print('Paired surface changes', dict(links), 'road detail', dict(roads))


if __name__ == '__main__':
    unittest.main()
