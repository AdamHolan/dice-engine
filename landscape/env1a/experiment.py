"""Paired Kiln Cut experiment. Retain the evidence behind each atlas row."""
import argparse
from collections import Counter
from pathlib import Path

import atlas
import geometry
import journeys
import pairs

ARMS = ('aligned', 'shifted')


def observe(pair, build):
    view = dict(seed=pair['seed'], offset_m=pair['offset_m'], changed_links=None)
    evidence = {}
    for name in ARMS:
        site = pair[name]
        if site is None:
            view[name] = None
            continue
        case = pairs.baseline.evaluate(site, build)
        evidence[name] = case
        arm = view[name] = dict(site=case['site'], rejection=case['rejection'])
        if case['rejection'] is None:
            arm.update(nodes=site['nodes'],
                       tracks={e['id']: e['path'] for e in case['surface']['edges']},
                       geometry=geometry.measure(case['histories']['working']),
                       journeys=journeys.measure(case))
    if view['shifted'] and view['shifted']['rejection'] is None:
        view['changed_links'] = journeys.changed_links(evidence['aligned'], evidence['shifted'])
    return view, evidence


def transitions(rows, predicate):
    groups = {key: [] for key in ('neither', 'gained', 'lost', 'retained')}
    for row in rows:
        before, after = (predicate(row[k]) for k in ARMS)
        key = ('retained' if after else 'lost') if before else ('gained' if after else 'neither')
        groups[key].append(row['seed'])
    return groups


def summarize(rows):
    both = [r for r in rows if r['changed_links'] is not None]
    result = dict(total=len(rows), paired=len(both),
                  contacts=transitions(both, lambda a: bool(a['geometry']['through'])),
                  changed_links=dict(Counter(k for r in both for k in r['changed_links'])))
    for name in ARMS:
        connected = [r[name]['geometry'] for r in both if r[name]['geometry']['through']]
        result[name] = dict(
            rejected=[r['seed'] for r in rows if r[name] and r[name]['rejection']],
            connected=len(connected),
            turn_counts=dict(Counter(str(len(g['turns'])) for g in connected)),
            blind_tails=sum(len(g['blind']) for g in connected),
            bent_tails_on=[r['seed'] for r in both if r[name]['geometry']['through']
                           and r[name]['geometry']['blind_turns']])
    for direction in journeys.DIRECTIONS:
        def effect(arm):
            return arm['journeys'][direction]['effect']
        counts = {k: dict(Counter(effect(r[k]) for r in both)) for k in ARMS}
        counts['benefit'] = transitions(both, lambda a: effect(a) in ('faster', 'opened'))
        result[direction] = counts
    return result


def generate(build=pairs.BUILD):
    cases, maps, evidence = [], [], []
    for pair in pairs.iter_pairs(build):
        view, observations = observe(pair, build)
        cases.append(view)
        evidence.append(observations)
        maps.append(pairs.baseline.map_data(pair['aligned']))
    display = dict(version=1, synthetic=False, demo=pairs.DEMO, cases=cases)
    results = dict(display, summary=summarize(cases), queries=pairs.baseline.QUERIES,
                   evidence=evidence)
    return results, atlas.render(dict(display, maps=maps))


def write(build):
    results, page = generate(build)
    folder = build / 'env1a'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'results.json').write_text(pairs.inputs.canonical(results)+'\n', encoding='utf-8')
    (folder / 'atlas.html').write_text(page, encoding='utf-8')
    print(pairs.inputs.canonical(results['summary']))
    print(folder / 'atlas.html')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', nargs='?', type=Path, default=pairs.BUILD)
    write(parser.parse_args().build.resolve())
