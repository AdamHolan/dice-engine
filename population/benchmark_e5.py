"""Matched interventions with identical starting counts in each seed."""
import argparse
import json
from pathlib import Path
from statistics import median
from tempfile import TemporaryDirectory

from benchmark import run
from pilot import TOPICS


def trial(n, seed, mask):
    args = ['--count', n, '--seed', seed, '--affected', max(1, (n//20+2)//10),
            '--pooled', '--history', '--local', '--relevance', '--decay', '--news', 'shared']
    args += [flag for i, flag in enumerate(('--origins','--interests','--bulletins'))
             if mask & (1 << i)]
    result = run(*args, '--days', 30)
    if seed == 42:
        with TemporaryDirectory() as tmp:
            path = Path(tmp)/'day8.sqlite'
            run(*args, '--days', 8, '--save', path)
            again = run('--load', path, '--days', 22)
        for field in ('records_sha256', 'news_sha256', 'history_sha256', 'cohorts'):
            if again[field] != result[field]:
                raise RuntimeError(f'checkpoint mismatch {field} for {args}')
    for topic, groups in result['cohorts'].items():
        total = sum(g['initial']+g['personal']+g['notice'] for g in groups.values())
        if (total != result['topics'][topic]['total'] or groups['outside']['notice']
                or sum(g['population'] for g in groups.values()) != n):
            raise RuntimeError(f'bad cohort totals for {topic}')
    return result


def report(mask, rows):
    def audience(topic, group):
        totals = [r['cohorts'][topic][group] for r in rows]
        eligible = sum(g['population'] - g['initial'] for g in totals)
        reached = sum(g['personal'] + g['notice'] for g in totals)
        return round(100 * reached / eligible, 2) if eligible else None
    print(json.dumps(dict(mask=mask, n=rows[0]['n'], seeds=[r['seed'] for r in rows],
          day_ms=round(median(sum(r['ms'][k] for k in
              ('economy_mean','social_mean','journal_copy_mean')) for r in rows), 3),
          generate_ms=round(median(r['ms']['generate'] for r in rows), 3),
          peak_kib=median(r['peak_rss_kib'] for r in rows),
          journal_bytes=median(r['history_bytes'] for r in rows),
          reach={t:median(r['topics'][t]['total'] for r in rows) for t in TOPICS},
          secondary_pct={t:[audience(t, g) for g in ('inside','outside')] for t in TOPICS[1:]},
          notices={t:median(r['cohorts'][t]['inside']['notice'] for r in rows)
                   for t in TOPICS[1:]})), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--count', type=int, default=300000)
    parser.add_argument('--seeds', type=int, nargs='+', default=[0,1,2,3,4,42])
    args = parser.parse_args()
    rows = [[] for _ in range(8)]
    for j, seed in enumerate(args.seeds):
        for step in range(8):
            mask = (step+j) % 8
            rows[mask].append(trial(args.count, seed, mask))
        for key in ('unpaid','short_person_days','households_ever_short','witnesses'):
            if len({row[-1][key] for row in rows}) != 1:
                raise RuntimeError(f'unmatched {key}')
        for topic in TOPICS:
            if len({row[-1]['topics'][topic]['initial'] for row in rows}) != 1:
                raise RuntimeError(f'unmatched initial audience for {topic}')
    for mask, series in enumerate(rows):
        report(mask, series)


if __name__ == '__main__':
    main()
