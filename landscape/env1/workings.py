"""ENV1 independent drives. Paths use east and south metres and floor cm.

Rank a full bed-grid advance by midpoint clay thickness in the excavation
below ground (cm) times bilinear richness, rounded down. A turn costs the
equivalent of 10 richness points across a 200 cm face. Require a positive
score. This estimates local yield without modelling tonnage.
Cover and grade are longitudinal centreline tests. No groundwater model.
"""
from copy import deepcopy
import ctypes as c
from pathlib import Path

import inputs

CREWS = ('west', 'east')
MIN_COVER_CM = 50
STOPS = (
    'Remaining budget cannot pay for another full advance',
    'No unworked neighbouring face in bounds',
    'Grade-limited floor would emerge above or at ground',
    'Insufficient roof cover beyond the entrance cut',
    'No recoverable clay at the sampled face',
    'Clay yield does not pay for a turn',
)


class _Site(c.Structure):
    _fields_ = [(key, c.c_int) for key in
                'cols rows step clay_cols clay_rows clay_step bottom top budget_m grade height min_cover'.split()]


class _Station(c.Structure):
    _fields_ = [(key, c.c_int) for key in 'x y z roof length clay score'.split()]

    def point(self):
        return self.x, self.y, self.z


def _grid(grid, field):
    w, h, step = grid['cols'], grid['rows'], grid['step_m']
    values = grid[field]
    if (not (2 <= w <= 10000 and 2 <= h <= 10000 and 1 <= step <= 1000)
            or len(values) != w*h):
        raise ValueError('bad grid dimensions')
    return (c.c_int * len(values))(*values)


def _plans(site, build):
    terrain, clay, limits = site['terrain'], site['clay'], site['limits']
    bed = _grid(terrain, 'bed_cm')
    richness = _grid(clay, 'richness')
    spec = _Site(terrain['cols'], terrain['rows'], terrain['step_m'],
                 clay['cols'], clay['rows'], clay['step_m'], clay['bottom_cm'], clay['top_cm'],
                 limits['max_dig_m_per_crew'], limits['max_grade_per_mille'],
                 limits['gallery_height_cm'], MIN_COVER_CM)
    xmax, ymax = (spec.cols-1)*spec.step, (spec.rows-1)*spec.step
    if (xmax > (spec.clay_cols-1)*spec.clay_step or ymax > (spec.clay_rows-1)*spec.clay_step
            or not 0 <= spec.budget_m <= inputs.LIMITS['max_dig_m_per_crew']
            or not 0 <= spec.grade <= inputs.LIMITS['max_grade_per_mille']):
        raise ValueError('invalid clay extent or excavation limits')

    dig = c.CDLL(str(Path(build).resolve() / 'env1_workings.so')).env1_dig
    dig.argtypes = [c.POINTER(_Site), c.POINTER(c.c_int), c.POINTER(c.c_int),
                    c.POINTER(_Station), c.c_int, c.POINTER(c.c_int)]
    dig.restype = c.c_int
    plans, stops = {}, {}
    for side in CREWS:
        x, y, z = site['nodes'][side]
        if (not (0 <= x <= xmax and 0 <= y <= ymax) or x % spec.step or y % spec.step
                or bed[y//spec.step * spec.cols + x//spec.step] != z):
            raise ValueError('mouth must be on the bed grid')
        stations = (_Station * (1 + spec.budget_m // spec.step))()
        stations[0] = _Station(x, y, z)
        count = c.c_int()
        reason = dig(c.byref(spec), bed, richness, stations, len(stations), c.byref(count))
        if reason < 0:
            raise RuntimeError('excavation exceeded station capacity')
        plans[side], stops[side] = stations[:count.value], STOPS[reason]
    return plans, stops


def _excavate(plans, stops):
    """Advance one station per round. Stop on breaking into an existing void.

    A simultaneous breakthrough stops both crews. If one had already dug
    past the junction, preserve its work and let that independent face run.
    No re-ranking or searching for a connection after scoring.
    """
    done = {side: path[:1] for side, path in plans.items()}
    occupied = {path[0].point() for path in done.values()}
    active = set(CREWS)
    for i in range(1, max(map(len, plans.values()))):
        arrivals = {}
        for side in CREWS:
            if side in active and i < len(plans[side]):
                q = plans[side][i]
                done[side].append(q)
                arrivals.setdefault(q.point(), []).append(side)
        for point, sides in arrivals.items():
            if point in occupied or len(sides) > 1:
                for side in sides:
                    stops[side] = 'Broke into another working at a shared station'
                    active.remove(side)
            occupied.add(point)
    return done


def _cost(path, width):
    # Rough walking at 1 m/s plus 10 s per metre of ascent. Round once
    # per directed leg. The frozen 130 cm gallery excludes a loaded cart.
    level = up = down = 0
    for a, b in zip(path, path[1:]):
        level += abs(a[0]-b[0]) + abs(a[1]-b[1])
        up += max(0, b[2]-a[2])
        down += max(0, a[2]-b[2])
    foot = [level + (h+9)//10 for h in (up, down)]
    if width < inputs.MIN_WIDTH_CM['foot']:
        foot = [None, None]
    return {'foot': foot, 'cart': [None, None]}


def _graph(part, drives, limits):
    # Emit west then east, in excavation order. Split only at exact
    # common 3D stations and tips. No snapping or proximity joins.
    nodes, edges = part['nodes'], part['edges']
    keys = {tuple(point): key for key, point in nodes.items()}
    shared = set.intersection(*({p.point() for p in drive} for drive in drives.values()))
    width, height = limits['gallery_width_cm'], limits['gallery_height_cm']
    staging = None
    for side, drive in drives.items():
        part['crews'][side] = dict(
            length_cm=sum(p.length for p in drive),
            path=[list(p.point()) for p in drive],
            roof_cm=[p.roof for p in drive],
            yield_index=[p.clay for p in drive[1:]],
            scores=[p.score for p in drive[1:]])
        start = 0
        for i in range(1, len(drive)):
            point = drive[i].point()
            if point not in shared and i != len(drive)-1:
                continue
            name = keys.setdefault(point, f'b_node_{len(keys)}')
            nodes[name] = list(point)
            path = [list(p.point()) for p in drive[start:i+1]]
            edge = dict(id=f'b_{side}_{start}', a=keys[drive[start].point()], b=name,
                        width_cm=width, height_cm=height, path=path, seconds=_cost(path, width))
            edges.append(edge)
            # Leave staging at the first fully covered interior station.
            # Neither reachability nor time savings affect placement.
            if staging is None:
                for k in range(start+1, i):
                    if drive[k].roof >= MIN_COVER_CM:
                        staging = dict(id='staging', edge=edge['id'], index=k-start)
                        break
            start = i
    if not shared:
        part['reasons'].append('No shared station between the two mouths')
    if edges:
        part['reasons'].append('Gallery too narrow for a loaded cart')
    for side, path in drives.items():
        if len(path) == 1:
            part['reasons'].append(f"{side}: {part['stops'][side]}")
    return staging


def generate(site, build=inputs.BUILD):
    """Return independent JSON parts. Per-crew scores correspond to path[1:]."""
    if site['rejection'] is not None:
        raise ValueError(site['rejection'])
    plans, stops = _plans(site, build)
    drives = _excavate(plans, stops)
    mouths = {name: list(site['nodes'][name]) for name in CREWS}
    untouched = dict(site=site['id'], kind='untouched', nodes=mouths, edges=[],
                     block=None, reasons=['No excavation'])
    working = dict(site=site['id'], kind='working', nodes=deepcopy(mouths), edges=[],
                   block=None, reasons=[], crews={}, stops=stops)
    staging = _graph(working, drives, site['limits'])
    abandoned = deepcopy(working)
    abandoned.update(kind='abandoned', block=staging)
    if staging is None:
        abandoned['reasons'].append('No covered interior station for staging')
    result = dict(untouched=untouched, working=working, abandoned=abandoned)
    inputs.validate_histories(site, result)
    return result
