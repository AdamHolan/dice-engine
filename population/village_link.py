"""Disposable village appointment adapter. Single GM, between engine commands."""
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import sqlite3
import subprocess
import sys

PIN = Path(__file__).with_name('village5.json')
DIGEST = '64793230ca4bd9346ce698dc8498a54a21dbc646349d62811a28455ebb74697b'
SITES = {'commons':'Survey Commons', 'bank':'Survey Bank', 'garden':'Survey Garden'}


def village():
    raw = PIN.read_bytes()
    if sha256(raw).hexdigest() != DIGEST:
        raise ValueError('village revision mismatch')
    return json.loads(raw)


def roster(data, day, site):
    if not 1 <= day <= len(data['days']) or site not in data['places']:
        raise ValueError('unknown day or site')
    return {f'v5-r{i}': data['homes'][i] for i, action in enumerate(data['days'][day-1])
            if data['destinations'][int(action)] == site}


def call(game, save, op, *args, doc=None):
    p = subprocess.run([game, op, save, *args], text=True, capture_output=True,
                       input=json.dumps(doc) if doc else None, timeout=20)
    if p.returncode:
        raise RuntimeError((op, args, p.stderr, p.stdout))
    return p.stdout


def read(save):
    return closing(sqlite3.connect(Path(save).resolve().as_uri()+'?mode=ro', uri=True))


def fact(key, value, audience=('gm',)):
    return dict(key=key, kind='knowledge', value=value, audience=list(audience))


def remember(game, save, key, facts):
    call(game, save, 'dm', 'remember', key, '-', doc=dict(facts=facts))


def schedule(game, save, day, site, due, roles):
    """One deliberate appointment per scratch branch. No implied bystanders."""
    data = village()
    people = roster(data, day, site)
    if len(roles) != 2 or len(set(roles)) != 2 or not set(roles) <= people.keys():
        raise ValueError('expected two distinct scheduled visitors')
    with read(save) as db:
        now, = db.execute('SELECT seconds FROM play_state').fetchone()
        if type(due) is not int or due <= now:
            raise ValueError('expected a future deadline')
        locations = {}
        for name, title in SITES.items():
            [(location,)] = db.execute("SELECT id FROM world_record WHERE kind='location' AND title=?", (title,))
            locations[name] = dict(location=location, tile=data['places'][name])
        for who in roles:
            if not db.execute('SELECT 1 FROM npc_combatant WHERE id=?', (who,)).fetchone():
                raise ValueError('unbound resident')
    plan = dict(pin=DIGEST, trial=data['trial'], day=day, site=site, due=due, closes=due+15,
                places=locations, roles=list(roles), homes={who:people[who] for who in roles})
    remember(game, save, 'v5-plan', [fact('v5-plan', plan)])


def sync(game, save):
    """Resolve once during the agreed window. Replay a saved result verbatim."""
    data = village()
    with read(save) as db:
        records = {k:json.loads(v) for k,v in db.execute(
            "SELECT key,content FROM dm_fact WHERE id IN ('v5-plan','v5-result')")}
        plan = records.get('v5-plan', {})
        if plan.get('pin') != DIGEST or plan.get('trial') != data['trial']:
            raise ValueError('unbound save')
        if 'v5-result' in records:
            return records['v5-result']
        now, = db.execute('SELECT seconds FROM play_state').fetchone()
        if now < plan['due']:
            return dict(pending=plan['due']-now)
        if now >= plan['closes']:
            raise ValueError('missed appointment window, cannot infer past presence')
        location = plan['places'][plan['site']]['location']
        available = []
        for who in plan['roles']:
            row = db.execute('''SELECT location_id=? AND hp>0 AND NOT petrified
                AND NOT EXISTS(SELECT 1 FROM npc_journey WHERE npc_id=n.id AND travelling)
                AND NOT EXISTS(SELECT 1 FROM encounter_fighter WHERE npc_id=n.id AND active)
                FROM npc_combatant n WHERE id=?''', (location, who)).fetchone()
            if row is None:
                raise ValueError('missing resident')
            if row[0]:
                available.append(who)
    status = 'met' if len(available)==2 else 'missed'
    result = dict(status=status, available=available, seconds=now)
    facts = [fact('v5-result', result)]
    if available:
        note = 'We completed the handoff.' if status=='met' else 'I was ready, but the handoff did not happen.'
        facts.append(fact('v5-meeting', note, ['npc:'+who for who in available]))
    remember(game, save, 'v5-result', facts)
    return result


if __name__ == '__main__':
    print(json.dumps(sync(Path(sys.argv[1])/'treedale', sys.argv[2])))
