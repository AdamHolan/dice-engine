"""Physical geometry of two ENV1 drives, independent of travel and staging."""
from collections import defaultdict


def _crossings(west, east):
    # At most 11 advances per crew. Search the union of actual steps,
    # collapsing the duplicate segment of a simultaneous station exchange.
    neighbors = defaultdict(set)
    for drive in (west, east):
        for a, b in zip(drive, drive[1:]):
            neighbors[a].add(b)
            neighbors[b].add(a)

    pending = [[west[0]]]
    while pending:
        path = pending.pop()
        if path[-1] == east[0]:
            yield path
            continue
        for point in neighbors[path[-1]]:
            if point not in path:
                pending.append(path + [point])


def _turns(path, start=0):
    """Bends at or beyond start, retaining the incoming heading at a junction."""
    def heading(a, b):
        # The original generator takes equal cardinal steps in the XY plane.
        return b[0] - a[0], b[1] - a[1]

    return [list(path[i]) for i in range(max(1, start), len(path)-1)
            if heading(path[i-1], path[i]) != heading(path[i], path[i+1])]


def measure(working):
    """Return exact contact stations, one canonical crossing and blind drives."""
    west, east = (list(map(tuple, working['crews'][side]['path']))
                  for side in ('west', 'east'))
    contacts = sorted(set(west).intersection(east))
    routes = list(_crossings(west, east)) if contacts else []
    through = min(routes, key=lambda path: (len(path), path), default=[])

    # Each crew starts at its mouth and never revisits a station. Only the
    # suffix after its last station on ANY crossing can be a blind tail.
    # Without a crossing the entire nonempty drive is blind.
    connected = {p for path in routes for p in path}
    blind, blind_turns = [], []
    for drive in (west, east):
        start = max((i for i, p in enumerate(drive) if p in connected), default=0)
        if start + 1 < len(drive):
            blind.append([list(p) for p in drive[start:]])
            blind_turns.extend(_turns(drive, start))

    return dict(contacts=[list(p) for p in contacts],
                through=[list(p) for p in through], turns=_turns(through),
                blind=blind, blind_turns=blind_turns)
