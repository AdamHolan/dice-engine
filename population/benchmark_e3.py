"""Matched E3 experiments. Report the full factorial design as JSON lines."""
from argparse import ArgumentParser
import json
from pathlib import Path
from statistics import median
from tempfile import TemporaryDirectory

from benchmark import run
from pilot import LOCAL, RELEVANCE, DECAY, RENEW


def trial(n, affected, seed, rules, replay):
    args = ['--count', n, '--seed', seed, '--affected', affected, '--pooled', '--history']
    for bit, flag in ((LOCAL, '--local'), (RELEVANCE, '--relevance'), (DECAY, '--decay'),
                      (RENEW, '--renew-on-payment')):
        if rules & bit:
            args.append(flag)
    result = run(*args, '--days', 30)
    if replay:
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / 'd8.sqlite'
            run(*args, '--days', 8, '--save', path)
            after = run('--load', path, '--days', 22)
        for key in ('records_sha256', 'history_sha256', 'rules', 'audience'):
            if result[key] != after[key]:
                raise RuntimeError(f'replay mismatch {key} for {args}')
    if sum(result['audience']['reports_by_slot']) != result['informed']-result['witnesses']:
        raise RuntimeError('source count mismatch')
    return result


def report(n, affected, rules, rows):
    reached = [r['informed'] for r in rows]
    def rate(group):
        total = sum(r['audience'][group+'_total'] for r in rows)
        heard = sum(r['audience'][group+'_reached'] for r in rows)
        return round(100*heard/total, 5) if total else None
    print(json.dumps(dict(n=n, affected=affected, rules=rules, reach=reached,
                          median_reach=median(reached), low_pct=rate('low'), high_pct=rate('high'),
                          median_cross_block=median(r['audience']['cross_block'] for r in rows),
                          median_history_bytes=median(r['history_bytes'] for r in rows),
                          median_generate_ms=round(median(r['ms']['generate'] for r in rows), 3),
                          median_day_ms=round(median(sum(r['ms'][k] for k in
                              ('economy_mean', 'social_mean', 'journal_copy_mean'))
                              for r in rows), 3))), flush=True)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--count', type=int, default=300000)
    parser.add_argument('--seeds', type=int, nargs='+', default=[0, 1, 2, 3, 4, 42])
    args = parser.parse_args()
    if not 5 <= args.count <= 1000000:
        parser.error('count must be 5 to 1,000,000')
    for affected in sorted({1, max(1, (args.count//20+2)//10)}):
        policies = [*range(8), 15]
        rows = {r: [] for r in policies}
        for index, seed in enumerate(args.seeds):
            # Rotate order so the same policy does not always run first.
            for j in range(len(policies)):
                rules = policies[(index+j) % len(policies)]
                rows[rules].append(trial(args.count, affected, seed, rules, index == 0))
            for key in ('short_person_days', 'households_ever_short', 'unpaid', 'witnesses'):
                if len({runs[-1][key] for runs in rows.values()}) != 1:
                    raise RuntimeError(f'unmatched {key}')
        for rules, runs in rows.items():
            report(args.count, affected, rules, runs)


if __name__ == '__main__':
    main()
