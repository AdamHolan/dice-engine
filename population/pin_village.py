"""Rebuild the selected W21b village, including individual daily choices."""
from hashlib import sha256
import json
from pathlib import Path
import sys

from village_candidates import ROOT, generate, day

PIN = ROOT/'village5.json'


def rebuild(build):
    world, r = generate(5, build)
    days = []
    activity = day.simulate(r, r['run'], r['people_seed'], build, days_out=days)
    if activity != r['activity'] or sha256(b''.join(days)).hexdigest() != activity['trace']:
        raise ValueError('activity replay diverged')
    rows = r['run']['history']
    places = dict(zip(('commons', 'bank', 'garden'), rows[0]['targets'], strict=True))
    if any(row['targets'] != list(places.values()) for row in rows):
        raise ValueError('inconsistent sites')
    data = dict(trial=r['id'], terrain=r['parent'], seed=r['seed'], width=world['w'],
                metres=world['metres'], places=places, doors={row['id']:row['door'] for row in rows},
                homes=[h for i,h in sorted(day.membership(r))], activities=['none', *r['activities']],
                destinations=[None, *(list(places)[j] for j in r['destinations'])],
                trace=activity['trace'], days=[''.join(map(str, row)) for row in days])
    return json.dumps(data, indent=2)+'\n'


if __name__ == '__main__':
    text = rebuild(Path(sys.argv[1]).resolve())
    if sys.argv[2:] == ['--check']:
        assert text == PIN.read_text(), 'village pin changed'
    else:
        PIN.open('x').write(text)
