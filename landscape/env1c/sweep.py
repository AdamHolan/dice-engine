"""Change one compile-time cost, retaining both placements and every seed."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'env1b'))
import compare
from compare import env, baseline, inputs, iter_pairs


def measure(run):
    rows = run['cases']
    summary = env.summarize(rows)
    drives = compare.drive_stats(run)
    for name in env.ARMS:
        metrics = summary[name]
        metrics.update(drives[name])
        metrics.update(parallel=[], useful=[], bent=[], detour=[], blind_paths=0)
        for row in rows:
            if row['changed_links'] is None:
                continue
            arm = row[name]
            g = arm['geometry']
            metrics['blind_paths'] += len(g['blind'])
            if compare.parallel(arm):
                metrics['parallel'].append(row['seed'])
            if arm['journeys']['outbound']['effect'] not in ('opened','faster'):
                continue
            metrics['useful'].append(row['seed'])
            if g['turns']:
                metrics['bent'].append(row['seed'])
            path = g['through']
            direct = sum(abs(path[-1][i]-path[0][i]) for i in (0,1))
            if (len(path)-1)*10 > direct:
                metrics['detour'].append(row['seed'])
    return summary


def generate(build, costs):
    out = build/'env1c'
    maps = []
    runs = {str(cost):dict(cases=[], evidence=[]) for cost in costs}
    for pair in iter_pairs(build):
        maps.append(baseline.map_data(pair['aligned']))
        for cost, run in runs.items():
            view, evidence = env.observe(pair, out/cost)
            run['cases'].append(view)
            run['evidence'].append(evidence)
    for cost, run in runs.items():
        run['summary'] = measure(run)
        run['vs_default'] = compare.compare(runs['2000']['cases'], run['cases'])
        for name in env.ARMS:
            m = run['summary'][name]
            print(cost, name, m['connected'], len(m['useful']), m['bent'], m['detour'],
                  len(m['parallel']), m['median_inward_m'], m['turns'])
    data = dict(version=1, queries=baseline.QUERIES, costs=costs, runs=runs)
    (out/'results.json').write_text(inputs.canonical(data)+'\n')
    return data, maps


def render(data, maps):
    series = []
    for cost in data['costs']:
        run = data['runs'][str(cost)]
        metrics = {}
        for arm in env.ARMS:
            summary = run['summary'][arm]
            metrics[arm] = {k: len(summary[k]) for k in ('useful','detour','parallel')}
            for k in ('connected','blind_paths','median_inward_m'):
                metrics[arm][k] = summary[k]
        series.append(dict(cost=cost, cases=run['cases'], metrics=metrics))
    # Start with a single copy of the displayed cases, then reference the
    # matching series in the chart. Map tiles are shared by all nine runs.
    page = env.atlas.render(dict(version=1, demo=80, synthetic=False, maps=maps,
                                 cases=data['runs']['1000']['cases'], sweep=series))
    slot = '<nav class="flex"'
    if page.count(slot) != 1 or page.count('</body>') != 1:
        raise ValueError('unexpected ENV1a template')
    return (page.replace(slot, (HERE/'chart.html').read_text()+slot)
            .replace('ENV1a</div>', 'ENV1c</div>')
            .replace('One hill, two entrance placements.', 'Nine turn penalties, two entrance placements.')
            .replace('</body>', '<script>'+ (HERE/'chart.js').read_text()+'</script></body>'))


if __name__ == '__main__':
    build = Path(sys.argv[1])
    data, maps = generate(build, list(map(int, sys.argv[2:])))
    (build/'env1c/atlas.html').write_text(render(data, maps), encoding='utf-8')
