"""W21b. One local economy per terrain, same people and arrival order."""
from collections import Counter
from copy import deepcopy
from hashlib import sha256
from heapq import heappop, heappush
import json
from pathlib import Path
import sys

import founding_day as day

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT.parent/'landscape'))
import settlement as land
import terrain

SEEDS = range(1, 9)
PEOPLE_SEED = 7


def distances(world, blocked):
    """Independent reverse search from bank, including diagonal clearance."""
    w, h = world['w'], world['h']
    f = world['friction']
    bank = world['bank']
    dist, parent, queue = {bank: 0}, {}, [(0, bank)]
    while queue:
        cost, i = heappop(queue)
        if cost != dist[i]:
            continue
        for dy in (-w, 0, w):
            for dx in (-1, 0, 1):
                j = i + dx + dy
                if not (0 <= i%w + dx < w and 0 <= j < w*h):
                    continue
                if j in blocked or i+dx in blocked or i+dy in blocked:
                    continue
                cm = world['metres'] * (141 if dx and dy else 100)
                total = cost + cm*(200+f[i]+f[j])//200
                if total < dist.get(j, float('inf')):
                    dist[j], parent[j] = total, i
                    heappush(queue, (total, j))
    return dist, parent


def access(world, rows, activity):
    w = world['w']
    bank = world['bank']
    blocked = {i for i, wet in enumerate(world['water']) if wet}
    busy = Counter()
    doors = {r['door'] for r in rows}
    for r in rows:
        blocked.update(r['footprint'])
        for i in r['routes'][1]['path']:
            if i not in doors and min(land.gap(i,t,w) for t in r['targets']) >= 3:
                busy[i] += activity['households'][r['id']]['visits'][1]
    before, _ = distances(world, blocked)
    assert all(before[r['door']] == r['routes'][1]['effort'] for r in rows)
    if not busy:
        return None
    tile = max(busy, key=lambda i: (busy[i], -i))
    after, parent = distances(world, blocked | {tile})
    alternatives = {}
    for r in rows:
        door = r['door']
        if door not in after:
            alternatives[r['id']] = None
        elif after[door] > before[door] or tile in r['routes'][1]['path']:
            path = [door]
            while path[-1] != bank:
                path.append(parent[path[-1]])
            assert tile not in path and after[door] >= before[door]
            alternatives[r['id']] = dict(path=path, extra_cm=after[door]-before[door])
    return dict(tile=tile, visits=busy[tile], alternatives=alternatives)


def generate(seed, build):
    world = land.from_terrain(seed, terrain.generate(seed, build))
    base = land.PROFILES['control']
    profile = dict(base, sizes=base['sizes']*3, priorities=base['priorities']*3)
    record = dict(parent=world['parent'], profile=profile, roster=land.members(profile))
    run = land.place(land.library(build/'settlement.so'), world, profile=profile)
    rows = run['history']
    if any(r['site'] < 0 for r in rows):
        return world, dict(seed=seed, parent=world['parent'], rejected=[r['id'] for r in rows if r['site'] < 0])
    activity = day.simulate(record, run, PEOPLE_SEED, build)
    test = access(world, rows, activity)
    if not test or not all(test['alternatives'].values()):
        raise ValueError(f'Seed {seed} requires a different closure trial')
    # Only cost enters the daily model. Keep original route geometry intact.
    adjusted = deepcopy(run)
    for row in adjusted['history']:
        alt = test['alternatives'].get(row['id'])
        if alt:
            row['routes'][1]['effort'] += alt['extra_cm']
    test['closure'] = day.simulate(record, adjusted, PEOPLE_SEED, build)
    record.update(seed=seed, run=run, activity=activity, people_seed=PEOPLE_SEED,
                  days=day.DAYS, access=test, activities=list(day.BASE), destinations=day.DEST)
    record['id'] = sha256(json.dumps(record, separators=(',', ':')).encode()).hexdigest()
    return world, record


def survey(build):
    out = []
    for seed in SEEDS:
        world, r = generate(seed, build)
        if 'rejected' in r:
            print(seed, 'unplaced homes', r['rejected'])
        else:
            a = r['access']
            print(seed, 'bank trips', r['activity']['visits'][1], 'through tile', a['visits'],
                  'after closure', a.get('closure', {}).get('visits'), flush=True)
            r['terrain'] = {k: world[k] for k in ('w','h','metres','water','cover')}
        out.append(r)
    return out


def render(records):
    return (ROOT/'village_template.html').read_text().replace(
        '/*SURVEY*/', json.dumps(records, separators=(',', ':')))


if __name__ == '__main__':
    build = Path(sys.argv[1]).resolve()
    records = survey(build)
    path = ROOT/'village_candidates.html'
    if sys.argv[2:] == ['--check']:
        assert path.read_text() == render(records), 'atlas replay mismatch'
    else:
        path.write_text(render(records))
