"""Matched private checkpoint reads. Run after the experiment, in its own process."""
import gc
from hashlib import sha256
from pathlib import Path
from statistics import median
from time import perf_counter_ns
import tracemalloc

import history as h
import reuse as u

BUILD = u.inputs.BUILD
ROOT = BUILD / 'env20'
SOURCE = Path(h.__file__)
TARGETS = [BUILD / f'env{i}/results.json' for i in (18, 19)]


def footprint(paths):
    return sum(p.stat().st_size for p in paths), sum(p.stat().st_blocks*512 for p in paths)


def verify():
    values = []
    for path in TARGETS:
        digest = sha256()
        with path.open('rb') as stream:
            while block := stream.read(8192):
                digest.update(block)
        values.append(digest.digest())
    return b''.join(values)


def cold(path):
    pins = verify()
    anchor = path.with_suffix('.pin').read_bytes()
    return h.History(path.read_bytes(), anchor, pins)


def sweep(history, sizes):
    checksum = 0
    for i, count in enumerate(sizes):
        for j in range(count):
            for mode in (0, 1):
                checksum += history.revisit(i, mode, j, 7)[0]
    return checksum


def timing(fn, *args):
    samples = []
    for _ in range(11):
        start = perf_counter_ns()
        fn(*args)
        samples.append(perf_counter_ns()-start)
    return median(samples)


def measure(rows, wide):
    path = ROOT / ('wide.bin' if wide else 'packed.bin')
    anchor = path.with_suffix('.pin')
    sizes = bytes(map(len, rows))
    start = h.encode(rows, False, wide)
    tracemalloc.start()
    final = h.encode(rows, True, wide)
    print('encoding live/peak', tracemalloc.get_traced_memory())
    tracemalloc.stop()
    if not wide:
        assert final == (ROOT / 'results.bin').read_bytes()
    path.write_bytes(final)
    anchor.write_bytes(sha256(final).digest())
    print(path.name, 'days 5,6,7 incl pin', len(start)+32, len(final)+32, len(final)+32,
          'logical/allocated', footprint([path, anchor]))
    gc.collect()
    tracemalloc.start()
    handle = cold(path)
    live, peak = tracemalloc.get_traced_memory()
    tracemalloc.reset_peak()
    checksum = sweep(handle, sizes)
    _, warm = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    print('cold live/peak, warm peak', live, peak, warm, 'checksum', checksum)
    print('median ns cold verify+open, warm sweep', timing(cold, path), timing(sweep, handle, sizes))
    return checksum


if __name__ == '__main__':
    tracemalloc.start()
    code = compile(SOURCE.read_bytes(), str(SOURCE), 'exec')
    namespace = {}
    exec(code, namespace)
    print('shared decoder live/peak', tracemalloc.get_traced_memory())
    tracemalloc.stop()
    print('shared source logical/allocated', footprint([SOURCE]))
    print('shared targets logical/allocated', footprint(TARGETS))
    tracemalloc.start()
    rows, totals = u.experiment(BUILD)
    print('shared simulation live/peak', tracemalloc.get_traced_memory())
    tracemalloc.stop()
    print('native input and output bytes', u.c.sizeof(u.Mine), u.c.sizeof(u.Trip))
    print('attempts', sum(map(len, rows))*2)
    baseline = measure(rows, True)
    candidate = measure(rows, False)
    if baseline != candidate:
        raise ValueError('projection mismatch')
