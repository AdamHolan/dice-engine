"""W21a disposable integration probe. No campaign or scene preparation."""
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory

from supper_scene import BASE, Seating, SocialSnapshot, run


class Gathering(Seating):
    def __init__(self, unavailable):
        super().__init__(1020, 60)
        self.snapshot = SocialSnapshot()
        self.unavailable = unavailable

    def choose(self, day, towns, labels):
        # Intervene after economic choices but before supper routing and pairing.
        if day == 120:
            for i in self.unavailable:
                labels[i] = 0
        super().choose(day, towns, labels)


def replay(build, unavailable=()):
    m = Gathering(unavailable)
    run(build, days=120, attendance=m)
    return m


def key(i):
    return f'resident-{i}'


def branch(build, save, roles, fight):
    def call(op, *args, doc=None):
        p = subprocess.run([build/'treedale', op, save, *args], text=True,
                           input=json.dumps(doc) if doc else None, capture_output=True)
        if p.returncode:
            raise RuntimeError((op, args, p.stdout, p.stderr))
        return p.stdout

    target, distant, nearby = map(key, roles)
    call('init', BASE/'fixtures/village.odm.workshop')
    call('actor-add', 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18',
         'deception', 'intimidation', 'insight', 'persuasion')
    call('play', 'arrival', 'worker', 'start', 'dao-v13')
    for actor, place in [(target, 'Willowbank'), (nearby, 'Willowbank'), (distant, 'South Road')]:
        call('npc-add', actor, actor, place, 'guard')
    if fight:
        call('play', 'opening', 'worker', 'fight', target, '--dice', '20', '1')
        call('play', 'strike', 'worker', 'cast', 'eldritch-blast '+target,
             '--dice', '20', '20', '6', '6')
        # Explicit GM annotation, never an automatic deduction by witnesses.
        call('dm', 'remember', 'cause', '-', doc=dict(facts=[
            dict(key='private-cause', kind='knowledge', audience=['gm'],
                 value='worker struck '+target+' with Eldritch Blast')]))
        assert 'private-cause' in call('dm', 'facts', 'gm')
        for audience in ['player', 'npc:'+nearby, 'npc:'+distant]:
            assert 'private-cause' not in call('dm', 'facts', audience)


def read_state(save, roles):
    with closing(sqlite3.connect(save.as_uri()+'?mode=ro', uri=True)) as db:
        witnesses = dict(db.execute('SELECT witness,took_part FROM witness_report'))
        hp = dict(db.execute('SELECT id,hp FROM npc_combatant'))
    return ({i for i in roles if hp[key(i)] == 0},
            {i: witnesses[key(i)] for i in roles if key(i) in witnesses})


def probe(build, folder):
    baseline = replay(build)
    # Reuse generated identities, never the named characters from the supper save.
    target, distant = baseline.pairs[0]
    nearby = baseline.pairs[1][0]
    roles = target, distant, nearby
    control, trial = folder/'control.sqlite', folder/'trial.sqlite'
    branch(build, control, roles, False)
    branch(build, trial, roles, True)
    absent, witnesses = read_state(trial, roles)
    assert absent == {target} and witnesses == {target: 1, nearby: 0}
    assert read_state(control, roles) == (set(), {})
    changed = replay(build, absent)
    before, after = baseline.snapshot.encounters, changed.snapshot.encounters
    assert before[:-1] == after[:-1]
    assert set(changed.guests) == set(baseline.guests) - absent
    labels, peers = after[-1]
    assert not labels[target] and peers[target] == -1 and target not in peers
    assert peers[distant] != target
    # Sensitivity control. Remove each diner separately without a fight.
    counts = {}
    for missing in baseline.guests:
        other = replay(build, {missing})
        history = other.snapshot.encounters
        assert history[:-1] == before[:-1]
        assert set(other.guests) == set(baseline.guests) - {missing}
        sites, contacts = history[-1]
        assert sites[missing] == 0 and contacts[missing] == -1 and missing not in contacts
        affected = {i for i, j in enumerate(contacts) if i != missing and before[-1][1][i] != j}
        assert affected.issubset(other.guests)
        counts[missing] = len(affected)
        if missing == target:
            assert history == after
    assert replay(build, read_state(trial, roles)[0]).snapshot.encounters == after
    print(dict(roles=roles, guests=(len(baseline.guests), len(changed.guests)),
               before=baseline.pairs, after=changed.pairs, changed_by_absence=counts))


if __name__ == '__main__':
    with TemporaryDirectory() as folder:
        probe(Path(sys.argv[1]).resolve(), Path(folder))
