"""ENV1 comparisons. Persist the four JSON arguments and replay them on load."""
import ctypes as c
from pathlib import Path

import inputs


def _name(record, field):
    if not isinstance(record, dict):
        raise ValueError('expected a JSON object')
    value = record.get(field)
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f'expected nonempty {field}')
    return value


def _join(surface, underground):
    # The caller has parts, not the full terrain. Only the four anchors are
    # exempt from the surface prefix. The two mouth positions must agree.
    anchors = {k: surface['nodes'][k] for k in ('yard', 'west', 'east', 'pit')}
    site = dict(id=_name(surface, 'site'), nodes=anchors, rejection=None)
    inputs.validate_part(site, surface, 'surface')
    if underground['kind'] not in inputs.HISTORIES:
        raise ValueError('expected one underground history')
    inputs.validate_part(site, underground, underground['kind'])
    nodes = sorted(surface['nodes'].keys() | underground['nodes'].keys())
    if len(nodes) > 512:
        raise ValueError('village_routes supports at most 512 nodes')
    return {node: i for i, node in enumerate(nodes)}


def _replay(underground, events):
    edges = {edge['id'] for edge in underground['edges']}
    block = underground['block']
    opened = edges.copy()
    if block is not None:
        opened.remove(block['edge'])

    # Unknown, seen blocked and seen open are distinct. Only a transition
    # from blocked to open is possible, so an older report cannot undo it.
    evidence = {}
    receipts = {}
    last = 0
    for event in events:
        key = _name(event, 'id')
        payload = inputs.canonical(event)
        if key in receipts:
            if receipts[key] != payload:
                raise ValueError(f'conflicting retry: {key}')
            continue
        receipts[key] = payload
        when = event['at_s']
        if type(when) is not int or when < last:
            raise ValueError('expected nondecreasing elapsed seconds')
        last = when

        kind = event['kind']
        if kind == 'clear':
            if block is None or event['block'] != block['id']:
                raise ValueError('no such remaining obstruction')
            opened.add(block['edge'])
            block = None
            continue
        if kind not in ('inspect', 'report'):
            raise ValueError('unknown event kind')
        actor = _name(event, 'actor')
        listed = event['edges']
        if not isinstance(listed, list) or not set(listed) <= edges:
            raise ValueError('expected underground edge IDs')
        if kind == 'report':
            source = evidence.get(_name(event, 'from'), {})
            if not set(listed) <= source.keys():
                raise ValueError('reporter lacks evidence')
        else:
            source = {edge: edge in opened for edge in listed}
        held = evidence.setdefault(actor, {})
        for edge in listed:
            held[edge] = held.get(edge, False) or source[edge]

    return opened, {actor: {edge for edge, state in held.items() if state}
                    for actor, held in evidence.items()}


class _Routes:
    """One mode and visibility set. Native ties keep the first minimum:
    direct before indirect, then intermediates in sorted node ID order.
    Equal parallel legs use the lexicographically first edge ID.
    """
    def __init__(self, route, index, edges, mode):
        self.n = n = len(index)
        self.seconds = (c.c_uint32 * (n*n))()
        self.hop = (c.c_uint32 * (n*n))()
        self.legs = {}
        for edge in edges:
            a, b = index[edge['a']], index[edge['b']]
            for slot, cost in zip((a*n+b, b*n+a), edge['seconds'][mode]):
                if cost is None:
                    continue
                if slot not in self.legs or (cost, edge['id']) < (self.seconds[slot], self.legs[slot]):
                    self.seconds[slot] = cost
                    self.legs[slot] = edge['id']
        if not route(self.seconds, self.hop, n):
            raise ValueError('invalid travel graph')

    def path(self, start, end):
        n = self.n
        if self.hop[start*n+end] == n:
            return dict(seconds=None, legs=[])
        legs = []
        here = start
        while here != end:
            there = self.hop[here*n+end]
            legs.append(self.legs[here*n+there])
            here = there
        return dict(seconds=self.seconds[start*n+end], legs=legs)


def compare(surface, underground, events, queries, build=inputs.BUILD):
    """Return hypothetical choices after replay. No mutations or implicit learning."""
    if not isinstance(events, list) or not isinstance(queries, list):
        raise ValueError('expected event and query lists')
    try:
        index = _join(surface, underground)
        opened, knowledge = _replay(underground, events)
    except (KeyError, TypeError, AttributeError) as exc:
        raise ValueError('invalid part or event') from exc

    route = c.CDLL(str(Path(build) / 'population.so')).village_routes
    route.argtypes = [c.POINTER(c.c_uint32), c.POINTER(c.c_uint32), c.c_uint]
    route.restype = c.c_int
    tables = {}

    def lookup(mode, allowed, start, end):
        key = (mode, frozenset(allowed))
        if key not in tables:
            edges = surface['edges'] + [e for e in underground['edges'] if e['id'] in allowed]
            tables[key] = _Routes(route, index, edges, mode)
        return tables[key].path(start, end)

    answers = []
    for query in queries:
        actor = _name(query, 'actor')
        mode = _name(query, 'mode')
        if mode not in inputs.MIN_WIDTH_CM:
            raise ValueError('unknown travel mode')
        try:
            start = index[_name(query, 'start')]
            end = index[_name(query, 'end')]
        except KeyError as exc:
            raise ValueError('unknown endpoint') from exc
        known = knowledge.get(actor, set())
        answers.append(dict(possible=lookup(mode, opened, start, end),
                            chosen=lookup(mode, known, start, end),
                            known_open=sorted(known)))
    return answers
