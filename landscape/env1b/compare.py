"""Run both native diggers on identical sites. Reuse ENV1a's evidence and maps."""
from statistics import median
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'env1a'))
import experiment as env
from pairs import baseline, inputs, iter_pairs


def parallel(arm):
    if arm['geometry']['through']:
        return False
    paths = arm['geometry']['blind']
    if len(paths) != 2 or any(len({p[1] for p in path}) != 1 for path in paths):
        return False
    west, east = paths
    return abs(west[0][1] - east[0][1]) == 10 and west[-1][0] >= east[-1][0]


def drive_stats(run):
    result = {}
    for name in env.ARMS:
        turns, advance, steps = [], [], []
        for row, evidence in zip(run['cases'], run['evidence'], strict=True):
            if row['changed_links'] is None:
                continue
            crews = evidence[name]['histories']['working']['crews']
            for side, sign in [('west', 1), ('east', -1)]:
                path = crews[side]['path']
                advance.append(sign * (path[-1][0] - path[0][0]))
                steps.append(len(path) - 1)
                turns.append(sum(a[0] != c[0] and a[1] != c[1] for a, c in zip(path, path[2:])))
        result[name] = dict(drives=len(steps), median_steps=median(steps),
                            median_inward_m=median(advance), turns=sum(turns))
    return result


def compare(before, after):
    rows = [(a, b) for a, b in zip(before, after, strict=True) if a['changed_links'] is not None]
    results = {}
    for arm in env.ARMS:
        records = [dict(seed=a['seed'], aligned=a[arm], shifted=b[arm]) for a, b in rows]
        metrics = dict(contact=lambda a: bool(a['geometry']['through']), parallel=parallel)
        for d in env.journeys.DIRECTIONS:
            metrics[d] = lambda a, key=d: a['journeys'][key]['effect'] in ('opened','faster')
        results[arm] = {key:env.transitions(records, fn) for key, fn in metrics.items()}
    return results


def render(control, free, maps):
    # Keep the original placement comparison intact, switching both panels together.
    page = env.atlas.render(dict(version=1, synthetic=False, demo=60, maps=maps,
                                 cases=control, free=free))
    slot = '<p class="push" id="changes">'
    if page.count(slot) != 1 or page.count('</body>') != 1:
        raise ValueError('ENV1a atlas template changed')
    controls = """<div class="flex"><label for="penalty">Turn cost</label>
    <select id="penalty"><option value="cases">Original · 2,000</option>
    <option value="free">Zero</option></select></div>"""
    toggle = """<script>
    const original = data.cases
    $('penalty').onchange = () => {
      data.cases = $('penalty').value==='free' ? data.free : original
      draw()
    }
    </script>"""
    return (page.replace(slot, controls+slot).replace('ENV1a</div>', 'ENV1b</div>')
            .replace('One hill, two entrance placements.', 'Change the turn cost for both placements.')
            .replace('</body>', toggle+'</body>'))


def run(build):
    out = build/'env1b'
    maps, arms = [], {}
    for cost in ('control','zero'):
        arms[cost] = dict(cases=[], evidence=[])
    for pair in iter_pairs(build):
        maps.append(baseline.map_data(pair['aligned']))
        for cost, lib in [('control',build), ('zero',out)]:
            view, evidence = env.observe(pair, lib)
            arms[cost]['cases'].append(view)
            arms[cost]['evidence'].append(evidence)
    for arm in arms.values():
        arm['summary'] = env.summarize(arm['cases'])
        arm['drives'] = drive_stats(arm)
    before, after = (arms[k]['cases'] for k in ('control','zero'))
    changes = compare(before, after)
    data = dict(version=1, queries=baseline.QUERIES, costs=dict(control=2000,zero=0),
                changes=changes, **arms)
    (out/'results.json').write_text(inputs.canonical(data)+'\n')
    (out/'atlas.html').write_text(render(before, after, maps), encoding='utf-8')
    for arm, metrics in changes.items():
        for name, groups in metrics.items():
            print(arm,name,{k:len(v) for k,v in groups.items()})


if __name__ == '__main__':
    run(Path(sys.argv[1]).resolve())
