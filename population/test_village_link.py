"""W21c. Never open a played save. All engine writes go to temporary paths."""
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

import village_link as link

BUILD = Path(sys.argv[1]).resolve()
GAME = BUILD/'treedale'
ROOT = Path(__file__).resolve().parents[1]
DATA = link.village()


def workshop(folder):
    doc = json.loads((ROOT/'fixtures/village.odm.workshop').read_text())
    for name, title in link.SITES.items():
        doc['locations'].append(dict(name=title, layoutDescription=f'Survey tile {DATA["places"][name]}.',
            connections=[v for k,v in link.SITES.items() if k!=name]))
    doc['locations'][0]['connections'].append(link.SITES['commons'])
    doc['locations'][-3]['connections'].append(doc['locations'][0]['name'])
    path = folder/'survey.odm.workshop'
    path.write_text(json.dumps(doc))
    return path


def fresh(save):
    return json.loads(subprocess.check_output([sys.executable, link.__file__, BUILD, save]))


def trial(folder, source, case, site='bank'):
    save = folder/(case+'.sqlite')
    def call(*args):
        return link.call(GAME, save, *args)
    call('init', source)
    call('actor-add','worker','Trial','3','8','14','14','8','12','18',
         'deception','intimidation','insight','persuasion')
    def play(key, *args):
        return call('play', key, 'worker', *args)
    play('arrival','start','dao-v13')
    play('enter','move',link.SITES['commons'])
    courier, receiver, other = list(link.roster(DATA, 1, site))[:3]
    for who, start in [(courier,'commons'), (receiver,site), (other,'commons')]:
        call('npc-add', who, who, link.SITES[start], 'guard')
    with link.read(save) as db:
        now, = db.execute('SELECT seconds FROM play_state').fetchone()
    if case=='control':
        wrong = next(iter(link.roster(DATA, 1, 'garden')))
        try:
            link.schedule(GAME, save, 1, site, now+120, [wrong, receiver])
        except ValueError as e:
            assert 'distinct scheduled visitors' in str(e)
        else:
            raise AssertionError('accepted a resident scheduled elsewhere')
        # Mere presence grants no automatic knowledge of the exchange.
        call('npc-schedule', other, link.SITES[site], '0')
    link.schedule(GAME, save, 1, site, now+120, [courier, receiver])
    assert fresh(save) == dict(pending=120)
    call('npc-schedule', courier, link.SITES[site], '90' if case=='delay' else '60')
    if case=='combat':
        play('opening','fight',courier,'--dice','20','1')
        play('strike','cast','eldritch-blast '+courier,'--dice','20','20','6','6')
        with link.read(save) as db:
            assert db.execute('SELECT hp FROM npc_combatant WHERE id=?',(courier,)).fetchone()==(0,)
            people = dict(db.execute('SELECT witness,took_part FROM witness_report'))
            assert people.get(other)==0 and receiver not in people
    if case in ('away','empty'):
        call('npc-schedule', receiver, link.SITES['commons'], '0')
    if case=='empty':
        call('npc-schedule', courier, link.SITES['garden'], '0')
    elapsed = 6 if case=='combat' else 0
    play('first','wait','1')
    assert fresh(save) == dict(pending=60-elapsed), fresh(save)
    play('deadline','wait','1')
    if case=='late':
        play('overshoot','wait','1')
        try:
            link.sync(GAME, save)
        except ValueError as e:
            assert 'missed appointment' in str(e)
            return
        raise AssertionError('silently backdated')
    outcome = fresh(save)
    met = case in ('control','garden')
    expected = [courier, receiver] if met else [receiver]
    if case in ('away','empty'):
        expected = [courier] if case=='away' else []
    assert outcome == dict(seconds=now+120+elapsed, available=expected, status='met' if met else 'missed'), outcome
    for who in [courier, receiver, other, 'player']:
        facts = call('dm','facts','player' if who=='player' else 'npc:'+who)
        assert ('v5-meeting' in facts) == (who in expected)
        assert all(word not in facts for word in ('v5-plan','v5-result','Eldritch','worker'))
    play('later','wait','1')
    assert fresh(save)==outcome
    with link.read(save) as db:
        if case=='delay':
            assert db.execute('SELECT a.location_id=b.location_id FROM npc_combatant a, npc_combatant b WHERE a.id=? AND b.id=?',
                              (courier, receiver)).fetchone() == (1,)
        assert db.execute("SELECT count(*) FROM dm_memory WHERE id='v5-result'").fetchone()==(1,)
    print(case, outcome)


with TemporaryDirectory() as tmp:
    folder = Path(tmp)
    source = workshop(folder)
    for case in ['control','delay','combat','away','empty','late','garden']:
        trial(folder, source, case, 'garden' if case=='garden' else 'bank')
