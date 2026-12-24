"""Frozen ENV1a inputs. Site selection uses terrain only."""
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
# ENV1 uses top-level sibling imports. Keep its experiment distinct from
# ENV1a's experiment.py and leave landscape/atlas.py off the search path.
_paths = sys.path[:]
try:
    sys.path[:0] = [str(HERE.parent / 'env1'), str(HERE.parent)]
    import inputs
    from env1 import experiment as baseline
finally:
    sys.path[:] = _paths

BUILD = inputs.BUILD
SEEDS = inputs.SEEDS
DEMO = inputs.DEMO


def example():
    """Fresh, synthetic atlas input. No terrain generation or solver calls."""
    return json.loads((HERE / 'example.json').read_text())


def _candidate(site, offset_m):
    grid = site['terrain']
    x, y, _ = site['nodes']['east']
    y += offset_m
    step, width = grid['step_m'], grid['cols']
    if x % step or y % step or not (step <= x < width * step and 0 <= y < grid['rows'] * step):
        return None, 'east mouth or west neighbor outside grid'
    i = y // step * width + x // step
    bed, water = grid['bed_cm'], grid['water']
    if water[i]:
        return None, 'east mouth under water'
    if water[i-1]:
        return None, 'west neighbor under water'
    if bed[i-1] <= bed[i]:
        return None, 'ground does not rise west of east mouth'
    if abs(bed[i] - site['nodes']['west'][2]) > 300:
        return None, 'mouth elevations differ by more than 300 cm'
    return [x, y, bed[i]], None


def make_pair(seed=DEMO, build=BUILD):
    """Return the original site and, on a qualifying ridge, one attempted shift."""
    aligned = inputs.make_site(seed, build)
    if aligned['rejection'] is not None:
        return dict(seed=seed, offset_m=None, aligned=aligned, shifted=None)
    step = aligned['terrain']['step_m']
    if step != 10:
        raise ValueError('ENV1a requires the original ten-metre grid')
    offset = step if seed % 2 == 0 else -step
    point, reason = _candidate(aligned, offset)
    shifted = deepcopy(aligned)
    del shifted['id']
    shifted['profile_cm'] = []  # The original east-west row no longer joins both mouths.
    shifted['rejection'] = reason
    if reason is None:
        shifted['nodes']['east'] = point
    else:
        shifted['nodes'] = {}
    shifted['id'] = 'env1a-' + sha256(inputs.canonical(shifted).encode()).hexdigest()
    return dict(seed=seed, offset_m=offset, aligned=aligned, shifted=shifted)


def iter_pairs(build=BUILD):
    """Stream all 100 original seeds once, retaining both kinds of rejection."""
    for seed in SEEDS:
        yield make_pair(seed, build)
