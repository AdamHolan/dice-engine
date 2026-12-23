"""Compare payroll alone, six independent budgets and one shared news slot."""
import argparse
import json
from pathlib import Path
from statistics import median, pstdev
from tempfile import TemporaryDirectory

from benchmark import run
from pilot import Population, TOPICS, U


def dispersion(n, seed, affected):
    # Same resident histories, regroup whole households across distant blocks.
    # Compare non-origin transmissions per 128 residents, omitting any tail.
    pop = Population(n, seed, 0, 1, 0, affected=affected, pooled=True, rules=7, news=2)
    pop.generate()
    pop.advance(30)
    blocks = n // 128
    if blocks < 2:
        return None
    counts = []
    for stride in (1, blocks):
        data = (U * (12*blocks))()
        pop.lib.news_counts(pop.data, pop.news, blocks*128, data, stride)
        counts.append([round(pstdev(a-b for a,b in zip(data[2*t+1::12], data[2*t::12])), 3)
                       for t in range(6)])
    return counts


def sample(n, seed, affected):
    base = ['--count', n, '--seed', seed, '--affected', affected,
            '--pooled', '--history', '--local', '--relevance', '--decay']
    args = [base, base+['--news','parallel'], base+['--news','shared']]
    results = [run(*a, '--days', 30) for a in args]
    for arg, result in zip(args, results):
        if seed == 42:
            with TemporaryDirectory() as tmp:
                path = Path(tmp)/'pilot.sqlite'
                run(*arg, '--days', 8, '--save', path)
                again = run('--load', path, '--days', 22)
            for key in ('records_sha256', 'news_sha256', 'history_sha256', 'topics'):
                if again[key] != result[key]:
                    raise RuntimeError(f'reload mismatch {key}')
    control, parallel, shared = results
    if control['records_sha256'] != parallel['records_sha256']:
        raise RuntimeError('parallel changed E3 payroll')
    for key in ('witnesses','unpaid','households_ever_short','short_person_days'):
        if len({r[key] for r in results}) != 1:
            raise RuntimeError(f'unmatched {key}')
    if any(parallel['topics'][t]['initial'] != shared['topics'][t]['initial'] for t in TOPICS):
        raise RuntimeError('unmatched origin counts')
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--count', type=int, default=300000)
    parser.add_argument('--affected', type=int, help='override number of delayed employers')
    parser.add_argument('--seeds', type=int, nargs='+', default=[0,1,2,3,4,42])
    args = parser.parse_args()
    n = args.count
    if not 5 <= n <= 1_000_000:
        parser.error('require 5 to 1,000,000 residents')
    affected = max(1, (n//20+2)//10)
    if args.affected is not None:
        if not 1 <= args.affected <= n//20+2:
            parser.error('require at least one existing workplace')
        affected = args.affected
    runs = [sample(n, seed, affected) for seed in args.seeds]
    for group in zip(*runs):
        print(json.dumps(dict(mode=group[0]['news'], n=n, affected=affected, seeds=args.seeds,
              day_ms=round(median(sum(r['ms'][k] for k in
                  ('economy_mean','social_mean','journal_copy_mean')) for r in group), 3),
              peak_kib=median(r['peak_rss_kib'] for r in group),
              journal_bytes=median(r['history_bytes'] for r in group),
              payroll=median(r['informed'] for r in group),
              topics={t: {k:median(r['topics'][t][k] for r in group) for k in ('initial','total')}
                      for t in group[0]['topics']})), flush=True)
    if n >= 256:
        pairs = [dispersion(n, seed, affected) for seed in args.seeds]
        print(json.dumps({name: {t:median(p[k][i] for p in pairs) for i,t in enumerate(TOPICS)}
                          for k,name in enumerate(('block_sd','regrouped_sd'))}))


if __name__ == '__main__':
    main()
