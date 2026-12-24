"""ENV1 integration. All times and paths in the atlas come from travel.compare."""
import argparse
import base64
from collections import Counter
import json
from pathlib import Path
import struct
from statistics import median

import inputs
import surface
import travel
import workings

HERE = Path(__file__).resolve().parent
QUERIES = [dict(actor=who, mode=mode, start=start, end=end)
           for start, end in [('yard', 'pit'), ('pit', 'yard')]
           for who, mode in [('walker', 'foot'), ('driver', 'cart'), ('resident', 'foot')]]


def stages(histories):
    """Matched observations at t=20. Assumed surveys are supplied explicitly."""
    def survey(part):
        ids = [e['id'] for e in part['edges']]
        return [dict(id='seen-' + actor, at_s=20, kind='inspect', actor=actor, edges=ids)
                for actor in ('walker', 'driver')]

    old = histories['abandoned']
    seen = survey(old)
    clear = [dict(id='move-1', at_s=10, kind='clear', block=old['block']['id'])] if old['block'] else []
    report = dict(id='tell-1', at_s=20, kind='report', actor='resident',
                  **{'from': 'walker'}, edges=seen[0]['edges'])
    return {
        'untouched': ('untouched', []),
        'working': ('working', survey(histories['working'])),
        'blocked': ('abandoned', seen),
        'cleared': ('abandoned', clear + seen),
        'reported': ('abandoned', clear + seen + [report]),
    }


def comparison(land, histories, build=inputs.BUILD):
    stages_out = {}
    for name, (kind, events) in stages(histories).items():
        result = travel.compare(land, histories[kind], events, QUERIES, build)
        stages_out[name] = dict(history=kind, events=events, answers=result)
    # Isolate the through route even when the best choice is still the road.
    approaches = dict(land, edges=[e for e in land['edges'] if e['id'] != 's_road'])
    route = travel.compare(approaches, histories['working'], [], QUERIES[::3], build)
    return stages_out, [r['possible'] for r in route]


def outcome(before, after):
    if before is None:
        return 'opened' if after is not None else 'unreachable'
    if after is None or after > before:
        raise ValueError('clearing reduced physical access')
    return 'faster' if after < before else 'unchanged'


def evaluate(site, build=inputs.BUILD):
    case = dict(seed=site['seed'], site=site['id'], terrain=site['terrain']['digest'],
                rejection=site['rejection'])
    if site['rejection']:
        return case
    land = surface.generate(site, build)
    histories = workings.generate(site, build)
    inputs.validate_part(site, land, 'surface')
    inputs.validate_histories(site, histories)
    phases, cut = comparison(land, histories, build)
    crews = histories['working']['crews']
    common = set.intersection(*(set(map(tuple, crew['path'])) for crew in crews.values()))
    results = []
    for direction in (0, 3):
        before, after = (phases[k]['answers'][direction]['possible']['seconds']
                         for k in ('blocked', 'cleared'))
        results.append(dict(effect=outcome(before, after), before=before, after=after,
                            saving=before-after if None not in (before, after) else None))
    case.update(surface=land, histories=histories, phases=phases, cut=cut,
                contacts=[list(p) for p in sorted(common)],
                comparison=results, profile_cm=site['profile_cm'],
                clay_cm=[site['clay']['bottom_cm'], site['clay']['top_cm']])
    return case


def summarize(cases):
    accepted = [c for c in cases if c['rejection'] is None]
    linked = [c for c in accepted if c['contacts']]
    # Count bends on the usable passage, excluding any blind extensions beyond contact.
    straight = []
    for case in linked:
        route = case['cut'][0]
        if route['seconds'] is None:
            continue
        working = case['histories']['working']
        row = working['nodes']['west'][1]
        segments = [e for e in working['edges'] if e['id'] in route['legs']]
        if segments and all(p[1] == row for e in segments for p in e['path']):
            straight.append(case['seed'])
    out = dict(total=len(cases), eligible=len(accepted), joined=len(linked), straight=straight,
               rejected=[c['seed'] for c in cases if c['rejection']],
               without_road=[c['seed'] for c in accepted if not any(
                   e['id']=='s_road' for e in c['surface']['edges'])],
               blind=[c['seed'] for c in accepted if not c['contacts']])
    for i, key in enumerate(('outbound','return')):
        groups = Counter(c['comparison'][i]['effect'] for c in accepted)
        saved = [c['comparison'][i]['saving'] for c in accepted
                 if c['comparison'][i]['effect']=='faster']
        out[key] = dict(counts=dict(groups),
                        savings_s=[min(saved),median(saved),max(saved)] if saved else [],
                        slower_cut=[c['seed'] for c in linked
                                    if c['cut'][i]['seconds'] is not None
                                    and c['comparison'][i]['before'] is not None
                                    and c['cut'][i]['seconds'] > c['comparison'][i]['before']])
    return out


def map_data(site):
    """Offset in cm relative to the local minimum, plus a water byte per point."""
    g = site['terrain']
    low = min(g['bed_cm'])
    pack = struct.Struct('<HB').pack
    raw = b''.join(pack(h-low, w) for h, w in zip(g['bed_cm'], g['water']))
    return dict(min_cm=low, cols=g['cols'], rows=g['rows'], step_m=g['step_m'], clay=site['clay'],
                pixels=base64.b64encode(raw).decode('ascii'))


def write_atlas(build):
    # Keep the pinned seed in the denominator once. Never replace unsuccessful cases.
    cases, maps = [], []
    for seed in inputs.SEEDS:
        site = inputs.make_site(seed, build)
        if seed == inputs.DEMO and site['id'] != inputs.example()['sample']['site_id']:
            raise ValueError('pinned terrain changed')
        cases.append(evaluate(site, build))
        maps.append(map_data(site))
    summary = summarize(cases)
    results = dict(version=1, demo=inputs.DEMO, queries=QUERIES, summary=summary, cases=cases)
    folder = build/'env1'
    folder.mkdir(exist_ok=True)
    (folder/'results.json').write_text(inputs.canonical(results)+'\n')
    template = (HERE/'atlas_template.html').read_text()
    if template.count('@@EXPERIMENT@@') != 1:
        raise ValueError('atlas data slot')
    payload = inputs.canonical(dict(results, maps=maps)).replace('<', r'\u003c')
    (folder/'atlas.html').write_text(template.replace('@@EXPERIMENT@@', payload))
    print(inputs.canonical({k:v for k,v in summary.items() if k not in ('blind','straight')}))
    print(folder/'atlas.html')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', nargs='?', type=Path, default=inputs.BUILD)
    write_atlas(parser.parse_args().build.resolve())
