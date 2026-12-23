"""Matched 30-day E2 runs. Each timing comes from a fresh process."""
from argparse import ArgumentParser
import json
from pathlib import Path
from statistics import median
from tempfile import TemporaryDirectory

from benchmark import run


def measure(n, affected, pooled, history, repeats):
    args = ['--count', n, '--affected', affected, '--seed', 42]
    if pooled:
        args.append('--pooled')
    if history:
        args.append('--history')
    trials = [run(*args, '--days', 30) for _ in range(repeats)]
    first = trials[0]
    with TemporaryDirectory() as tmp:
        path = Path(tmp) / 'day8.sqlite'
        run(*args, '--days', 8, '--save', path)
        resumed = run('--load', path, '--days', 22)
    for r in trials[1:] + [resumed]:
        for field in ('records_sha256', 'history_sha256'):
            if r[field] != first[field]:
                raise RuntimeError(f'{field} replay mismatch')
    report = {k:first[k] for k in ('n', 'affected', 'pooled', 'history', 'witnesses',
                                   'informed', 'short_person_days', 'households_ever_short',
                                   'events', 'history_bytes')}
    report['mean_day_ms'] = round(median(sum(r['ms'][k] for k in
        ('economy_mean','social_mean','journal_copy_mean')) for r in trials), 3)
    report['peak_rss_kib'] = median(r['peak_rss_kib'] for r in trials)
    print(json.dumps(report), flush=True)
    return first


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--count', type=int, default=300000)
    parser.add_argument('--repeats', type=int, default=3)
    args = parser.parse_args()
    if args.repeats < 1 or not 5 <= args.count <= 1000000:
        parser.error('require positive repeats and 5 to 1,000,000 residents')
    workplaces = args.count // 20 + 2
    for affected in sorted({0, 1, max(1, workplaces//10), workplaces}):
        separate = measure(args.count, affected, False, False, args.repeats)
        pooled = measure(args.count, affected, True, False, args.repeats)
        logged = measure(args.count, affected, True, True, args.repeats)
        if separate['informed'] != pooled['informed']:
            raise RuntimeError('budget policy affected news')
        if pooled['records_sha256'] != logged['records_sha256']:
            raise RuntimeError('history changed outcomes')


if __name__ == '__main__':
    main()
