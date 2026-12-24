"""One outer road and two independent approaches on the frozen ENV1 grid.

Survey one shared alignment per link, preferring a cart track (12% grade)
and falling back to a footpath (35%). Widths are design assumptions in cm,
not measurements from the 10 m samples. Minimize round-trip time for the
design mode. Use that path for both directions and all permitted travelers.
See surface.c for pace, resistance, ascent and braking coefficients.
"""
import ctypes as c
from threading import Lock

import inputs

# Stable order and orientation match the worked interchange example.
LINKS = (('s_road', 'yard', 'pit', 300),
         ('s_west', 'yard', 'west', 240),
         ('s_east', 'east', 'pit', 240))
_heap = Lock()


def _library(build):
    route = c.CDLL(str(build / 'env1_surface.so')).env1_surface
    route.argtypes = [c.c_int, c.c_int, c.POINTER(c.c_int32), c.POINTER(c.c_uint8),
                      c.POINTER(c.c_uint8), c.c_int, c.c_int, c.POINTER(c.c_int),
                      c.POINTER(c.c_int)]
    route.restype = c.c_int
    return route


def _anchors(nodes, grid):
    w, h = grid['cols'], grid['rows']
    indices = {}
    for name in ('yard', 'west', 'east', 'pit'):
        x, y, z = nodes[name]
        if x % 10 or y % 10 or not (0 <= x < 10*w and 0 <= y < 10*h):
            raise ValueError(f'{name} outside the surface grid or misaligned')
        i = y // 10 * w + x // 10
        if grid['bed_cm'][i] != z:
            raise ValueError(f'{name} elevation mismatch')
        indices[name] = i
    if len(set(indices.values())) != 4:
        raise ValueError('surface anchors must be distinct')
    return indices


def _mask(grid, indices, a, b):
    # Keep unrelated anchors out of each alignment. Crossings elsewhere
    # do not create graph junctions. Only the road must skirt the high
    # ground between the two lips, on whichever side the terrain permits.
    blocked = bytearray(grid['water'])
    for name, i in indices.items():
        if name not in (a, b):
            blocked[i] = 1
    if (a, b) == ('yard', 'pit'):
        w = grid['cols']
        west, east = indices['west'], indices['east']
        bed = grid['bed_cm']
        lip = max(bed[west], bed[east])
        for row in range(0, len(blocked), w):
            for i in range(row + west % w, row + east % w + 1):
                if bed[i] > lip:
                    blocked[i] = 1
    return blocked


def generate(site, build=inputs.BUILD):
    """Return a JSON surface part, retaining failures in link order."""
    if site['rejection'] is not None:
        raise ValueError(site['rejection'])
    grid = site['terrain']
    w, h = grid['cols'], grid['rows']
    size = w * h
    if grid['step_m'] != 10 or min(w, h) < 1 or size > 161*129:
        raise ValueError('unsupported surface grid')
    if any(len(grid[k]) != size for k in ('bed_cm', 'water', 'travel')):
        raise ValueError('surface grid length mismatch')
    if any(not 0 <= r <= 100 for r in grid['travel']):
        raise ValueError('surface resistance out of range')
    indices = _anchors(site['nodes'], grid)
    nodes = {key: list(site['nodes'][key]) for key in indices}
    bed = (c.c_int32 * size)(*grid['bed_cm'])
    resistance = (c.c_uint8 * size).from_buffer_copy(bytes(grid['travel']))
    path = (c.c_int * size)()
    times = (c.c_int * 4)()
    route = _library(build)
    edges, reasons = [], []
    for key, a, b, width in LINKS:
        mask = _mask(grid, indices, a, b)
        blocked = (c.c_uint8 * size).from_buffer(mask)
        with _heap:
            n = route(w, h, bed, resistance, blocked, indices[a], indices[b], path, times)
        if n == -1:
            raise ValueError('invalid surface endpoints or grid')
        if n == 0:
            reasons.append(f'{key}: no dry path in the permitted corridor')
            continue
        if n == -2:
            reasons.append(f'{key}: all dry paths exceed 35% grade')
            continue
        if not times[2]:
            width = 100
            reasons.append(f'{key}: no cart alignment within 12% grade, foot only')
        points = [[i % w * 10, i // w * 10, bed[i]] for i in path[:n]]
        seconds = {}
        for mode, offset in [('foot', 0), ('cart', 2)]:
            pair = []
            for direction, cs in zip(('forward', 'reverse'), times[offset:offset+2]):
                if cs > 86400 * 100:
                    reasons.append(f'{key}: {mode} {direction} exceeds 86400 seconds')
                    pair.append(None)
                else:
                    pair.append((cs + 99) // 100 if cs else None)
            seconds[mode] = pair
        edges.append(dict(id=key, a=a, b=b, width_cm=width, path=points, seconds=seconds))
    result = dict(site=site['id'], kind='surface', nodes=nodes, edges=edges,
                  block=None, reasons=reasons)
    inputs.validate_part(site, result, 'surface')
    return result
