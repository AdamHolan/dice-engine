"""ENV10. Would the owner spend a shift on this cache?"""
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import sys
from typing import NamedTuple

HERE = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(HERE / 'env9'), str(HERE / 'env6')]
import provisions as p
import cache_trial as cache

r = p.s.r
ENV9 = '3e787caf92072bf64a1e116ff7937124aeee6f14c8a90cdb2b0873a4aa951871'
LIMIT_CM = 30


class Belief(NamedTuple):
    wet: int = 2                 # Units per household member
    rises: tuple = (5, 10, 15)   # cm per shift, equally weighted
    forget: bool = False
    ties: bool = False


RULES = dict(fixed=None, remembered=Belief(), forgot=Belief(forget=True),
             tie_go=Belief(ties=True), slower=Belief(rises=(0, 5, 10)),
             no_stall=Belief(rises=(1, 5, 10)), faster=Belief(rises=(10, 15, 20)),
             ruined=Belief(wet=0), half=Belief(wet=4), intact=Belief(wet=8))


def offer(clearance, elapsed, belief):
    """Total replacement units over the guesses. None denotes the dry surface."""
    if clearance is None:
        return 4 * p.FULL * len(belief.rises)
    height = 0 if belief.forget else clearance
    total = 0
    for rise in belief.rises:
        depth = rise * elapsed - height
        if depth <= 0:
            total += 4 * p.FULL
        elif depth < LIMIT_CM:
            total += 4 * belief.wet
    return total


def plan(memory, place, belief):
    """Largest whole wage worth giving up, indexed by site and elapsed shift.

    A strict comparison subtracts one before integer division. The fixed
    control has no wage ceiling. No return observations enter this table.
    """
    if belief is None:
        return None
    return {seed: [(offer(heights[place], shift, belief) - int(not belief.ties))
                   // len(belief.rises) for shift in r.SHIFTS]
            for seed, heights in memory.items()}


def memories(build, sites):
    raw = (build / 'env5' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != cache.ENV5:
        raise ValueError('expected the frozen ENV5 ledger')
    levels = {}
    for site in json.loads(raw)['sites']:
        trial, = (row for row in site['trials'] if row['limit_cm'] == LIMIT_CM)
        levels[str(site['seed'])] = trial['neglect'][r.DEPOSIT_STEP - 1]['level_um']
    return {seed: {name: None if name == 'surface' else
                   (case['place']['far_um'] - levels[seed]) // cache.r.SCALE
                   for name, case in cases.items()} for seed, cases in sites.items()}


def group(window):
    """People with the same wait and wage decide alike. Keep their outcomes separate by portion."""
    groups = defaultdict(lambda: {amount: Counter() for amount in p.PORTIONS})
    unavailable = 0
    for pop in window['populations']:
        for i, trip in enumerate(pop['trips']):
            if trip is None:
                unavailable += 1
                continue
            key = (trip['day'] - window['deposit'], trip['wage'])
            for out in trip['outcomes']:
                groups[key][out['portion']].update(p.metrics(i, out))
    return groups, unavailable


def portion(condition, wet):
    return {'dry': p.FULL, 'wet': wet, 'left': 0}[condition]


def score(groups, sites, ceilings, place, wet, fields):
    """Score only after choosing. Decliners have the no-trip history."""
    went = Counter(dict.fromkeys(fields, 0))
    declined = Counter(went, still_usable=0)
    for seed, cases in sites.items():
        options = {o['step'] - r.DEPOSIT_STEP: o['outcome'] for o in cases[place]['options']}
        for (elapsed, wage), copies in groups.items():
            go = ceilings is None or wage <= ceilings[seed][elapsed - 1]
            state = options[elapsed]
            amount = portion(state, wet)
            outcomes = copies[amount]
            n = outcomes['ahead'] + outcomes['even'] + outcomes['behind']
            row = went if go else declined
            row.update(outcomes)
            row[state] += n
            row['shifts'] += n
            row['wages'] += n * wage
            if amount:
                row['usable'] += n
                if not go and portion(options[max(r.SHIFTS)], wet):
                    row['still_usable'] += n
    # On the declined side these are the outcomes the fixed trip would have
    # produced. Reversing the sign gives the change from always going.
    change = dict(resources=-declined['resources'], cash=-declined['cash'],
                  short_days=declined['relieved'] - declined['added'],
                  outside=declined['relieved_outside'] - declined['added_outside'])
    return dict(went=went, declined=declined, change=change)


def compare(window, sites, plans):
    groups, unavailable = group(window)
    fields = ('shifts', 'wages', 'dry', 'wet', 'left', 'usable', *window['uniform']['0'])
    results = {}
    for place in r.PLACES:
        results[place] = {}
        for name, ceilings in plans[place].items():
            rows = {str(wet): score(groups, sites, ceilings, place, wet, fields)
                    for wet in p.PORTIONS}
            results[place][name] = rows
            if ceilings is None:
                for wet, row in rows.items():
                    totals = dict(row['went'], no_trip=unavailable * len(sites))
                    expected = dict(window['placements'][place][wet], **window['physical'][place])
                    if any(totals.get(k, 0) != v for k, v in expected.items()):
                        raise ValueError('fixed return differs from ENV9')
    return dict(sample=window['sample'], deposit=window['deposit'],
                unavailable=unavailable * len(sites), placements=results)


def experiment(build):
    raw = (build / 'env9' / 'results.json').read_bytes()
    if sha256(raw).hexdigest() != ENV9:
        raise ValueError('expected the frozen ENV9 ledger')
    sites = r.placements(build)
    memory = memories(build, sites)
    plans = {place: {k: plan(memory, place, v) for k, v in RULES.items()} for place in r.PLACES}
    windows = [compare(w, sites, plans) for w in json.loads(raw)['windows']]
    rules = {k: v._asdict() if v else None for k, v in RULES.items()}
    return dict(source=ENV9, placements=r.ENV6, water=cache.ENV5, clearance_cm=memory,
                rules=rules, max_wage=plans, windows=windows)


def table(data):
    lines = ['Quarter survives when wet. Changes are relative to all affordable trips.',
             'sample       day  place       no opening      went    skipped    usable   at end   wage kept   resource change']
    for window in data['windows']:
        for place, rules in window['placements'].items():
            row = rules['remembered']['2']
            yes, no = row['went'], row['declined']
            lines.append(f"{window['sample']:12} {window['deposit']:3}  {place:8} {window['unavailable']:12}"
                         f" {yes['shifts']:9} {no['shifts']:10} {no['usable']:9} {no['still_usable']:8}"
                         f" {no['wages']:11} {row['change']['resources']:17}")
    lines.append('Original day 32 high placements. Change in resources by actual wet portion.')
    lines.append('belief         trips      ruined     quarter        half        full')
    for name, variants in data['windows'][0]['placements']['high'].items():
        lines.append(f"{name:11} {variants['2']['went']['shifts']:8}" +
                     ''.join(f"{variants[str(n)]['change']['resources']:12}" for n in p.PORTIONS))
    return '\n'.join(lines)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else r.inputs.BUILD
    data = experiment(root)
    folder = root / 'env10'
    folder.mkdir(exist_ok=True)
    (folder / 'results.json').write_text(r.inputs.canonical(data) + '\n')
    print(table(data))
