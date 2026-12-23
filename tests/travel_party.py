"""Persistent travel orders across separate DM processes and failed transactions."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, digest

fixture = Path(__file__).resolve().parents[1]/'fixtures/independent.odm.workshop'


def dm(*args):
    return json.loads(run('dm', save, *args))


def act(key, action, who):
    return dm('act', key, 'guest', action, who)


def reject(key, action, who, *extra):
    before = digest(save)
    run('dm', save, 'act', key, 'guest', action, who, *extra, fail=True)
    assert digest(save) == before


def npc(key):
    return run('npc', save, key)


with tempfile.TemporaryDirectory() as tmp:
    save = Path(tmp)/'test.sqlite'
    run('init',save,fixture)
    run('actor-add',save,'guest','Guest','1','14','14','12','10','10','12')
    dm('act','opening','guest','start')
    for key,name in [('one','Scout'),('two','Sage'),('three','Courier'),('four','Lookout')]:
        run('npc-add',save,key,name,'Haven','guard','7','0','0')
        if key != 'four':
            run('npc-side',save,key,'party')
    run('npc-purse',save,'one','36')
    run('npc-schedule',save,'three','North Track','180')
    # Simulate the previous save format. DM reads must never migrate.
    with sqlite3.connect(save) as db:
        db.executescript('DROP TABLE travel_party; PRAGMA user_version=72')
    before = digest(save)
    run('dm',save,'resume',fail=True)
    assert digest(save)==before
    run('look',save)
    assert dm('look','party')['party']==[]
    reject('hostile','recruit','four')
    reject('scheduled','recruit','three')
    reject('absent','stay','one')
    first = act('first','recruit','one')
    assert first==dm('receipt','first')==act('first','recruit','one')
    assert first['event']=='Scout joins you.'
    assert first['party']==[dict(name='Scout',order='follow')]
    reject('duplicate','recruit','one')
    reject('first','recruit','two')
    act('second','recruit','two')
    run('npc-side',save,'one','hostile',fail=True)
    run('npc-schedule',save,'one','North Track','0',fail=True)
    reject('bad','move','Missing')
    reject('extra','move','North Track','--dice','1')
    assert 'in Haven' in npc('one') and 'in Haven' in npc('two')
    # One incapacitated follower must not leave the other half moved.
    with sqlite3.connect(save) as db:
        db.execute("UPDATE npc_combatant SET petrified=1 WHERE id='two'")
    reject('blocked','move','North Track')
    assert 'in Haven' in npc('one')
    act('wait','stay','two')
    reject('stone','follow','two')
    with sqlite3.connect(save) as db:
        db.execute("UPDATE npc_combatant SET petrified=0 WHERE id='two'")
    out = act('out','move','North Track')
    assert out==act('out','move','North Track') and out['day']==2
    assert 'in North Track' in npc('one') and 'in Haven' in npc('two')
    assert 'Travel order: stay' in npc('two')
    reject('remote','follow','two')
    reject('remote','dismiss','two')
    assert dm('checkpoint')['party']==[dict(name='Sage',order='stay'),dict(name='Scout',order='follow')]
    facts = Path(tmp)/'facts.json'
    facts.write_text(json.dumps(dict(facts=[dict(key='debt',kind='knowledge',value='Private debt',audience=['npc:one'])])))
    dm('remember','memory',facts)
    act('home','move','Haven')
    act('resume','follow','two')
    act('together','move','North Track')
    assert all('in North Track' in npc(k) for k in ('one','two'))
    act('leave','dismiss','one')
    assert 'Side: party' in npc('one') and 'Travel order' not in npc('one')
    assert first==act('first','recruit','one')  # old receipt cannot rejoin
    assert dm('resume')['party']==[dict(name='Sage',order='follow')]
    act('back','move','Haven')
    reject('remote','recruit','one')
    run('npc-schedule',save,'one','Haven','0')
    dm('act','later','guest','wait','1')
    act('again','recruit','one')
    assert 'HP 7/11' in npc('one')
    act('dismiss-sage','dismiss','two')
    assert act('dismiss-scout','dismiss','one')['party']==[]
    assert dm('facts','npc:one')[0]['value']=='Private debt'
    assert not dm('facts','npc:two') and 'Private debt' not in str(dm('resume'))
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='one'").fetchone()==(36,)
        assert db.execute('PRAGMA foreign_key_check').fetchall()==[]
print('Travel membership, migration, split orders, rollback, reunion and private memory passed.')
