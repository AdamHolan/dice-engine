"""Travel summaries from evaluated ENV1 cases. No new routing or learning rules."""
import pairs

PHASES = ('blocked', 'cleared', 'reported')
DIRECTIONS = ('outbound', 'return')


def _choice(chosen):
    if chosen['seconds'] is None:
        return None
    # A crossing can use both surface approaches as well as the gallery.
    route = 'cut' if any(leg.startswith('b_') for leg in chosen['legs']) else 'road'
    return [route, chosen['seconds']]


def measure(case):
    """Keep the working cut distinct from the matched effect of moving staging."""
    abandoned = case['histories']['abandoned']
    block = abandoned['block']
    result = {'staging': None}
    if block is not None:
        edge = next(e for e in abandoned['edges'] if e['id'] == block['edge'])
        result['staging'] = list(edge['path'][block['index']])

    for direction, cut, change in zip(DIRECTIONS, case['cut'], case['comparison'], strict=True):
        result[direction] = dict(cut_s=cut['seconds'], effect=change['effect'],
                                 saving_s=change['saving'])

    for i, query in enumerate(pairs.baseline.QUERIES):
        direction = 'outbound' if query['start'] == 'yard' else 'return'
        result[direction][query['actor']] = [
            _choice(case['phases'][phase]['answers'][i]['chosen']) for phase in PHASES
        ]
    return result


def changed_links(aligned_case, shifted_case):
    """Compare surface routes between placements, independent of clearance."""
    def links(case):
        return {e['id']: (e['path'], e['width_cm'], e['seconds'])
                for e in case['surface']['edges']}

    before, after = links(aligned_case), links(shifted_case)
    return sorted(key for key in before.keys() | after.keys()
                  if before.get(key) != after.get(key))
