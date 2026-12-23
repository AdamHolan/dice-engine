"""Repeat matched 30-day workloads in separate processes, emitting JSON lines."""
import json
import random
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile

PILOT = Path(__file__).with_name('pilot.py')


def run(*args):
    return json.loads(subprocess.check_output([sys.executable, PILOT, *map(str, args)]))


def measure(n, wide):
    args = ['--count', n, '--late', '--seed', 42]
    if wide:
        args.append('--wide')
    samples = random.Random(42).sample(range(n), 20)
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/'pilot.sqlite'
        a = run(*args, '--days', 8, '--save', path)
        b = run('--load', path, '--days', 22, '--inspect', *samples)
        runs = [run(*args, '--days', 30) for _ in range(3)]
        if any(r['records_sha256'] != b['records_sha256'] for r in runs):
            raise RuntimeError('replay mismatch')
        report = dict(n=n, bytes_each=a['bytes_each'], checkpoint_bytes=path.stat().st_size,
                      save_ms=a['ms']['save'], load_ms=b['ms']['load'],
                      median_peak_rss_kib=median(r['peak_rss_kib'] for r in runs),
                      median_ms={k:median(r['ms'][k] for r in runs) for k in runs[0]['ms']})
        print(json.dumps(report), flush=True)
        return {k:b[k] for k in ('residents','informed','witnesses','short_person_days',
                                  'households_ever_short','unpaid')}


if __name__ == '__main__':
    for count in (10000, 300000, 1000000):
        if measure(count, False) != measure(count, True):
            raise RuntimeError('layout mismatch')
