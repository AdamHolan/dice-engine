"""Atomic, dated purchases at an independent workshop's ferry office."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, digest


def dm(*args):
    return json.loads(run('dm', save, *args))


def buy(key, target):
    return dm('act', key, 'guest', 'service', target)


def reject(key, target, *extra):
    before = digest(save)
    run('dm', save, 'act', key, 'guest', 'service', target, *extra, fail=True)
    assert digest(save) == before
    why = run('play',save,key,'guest','service',target,*extra,fail=True)
    assert digest(save) == before
    return why


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    save = root/'test.sqlite'
    source = root/'source.json'
    world = json.loads((Path(__file__).resolve().parents[1]/'fixtures/independent.odm.workshop').read_text())
    world['treedaleStart']['seconds'] = 86340
    source.write_text(json.dumps(world))
    run('init', save, source)
    run('actor-add',save,'guest','Guest','1','14','14','12','10','10','12')
    with sqlite3.connect(save) as db:
        db.executescript('DROP TABLE service_sale; DROP TABLE service_offer; PRAGMA user_version=75')
    before = digest(save)
    run('dm',save,'resume',fail=True)
    assert digest(save) == before
    run('world',save)
    draft = root/'draft.json'
    seat = dict(id='seat',name='Ferry seat',area='desk',priceCp=10,untilHour=0,capacity=1)
    ticket = dict(id='ticket',name='Quay permit',area='desk',priceCp=7,validSeconds=60)
    layout = dict(start_area='desk',areas=[dict(id='desk',name='Desk',x=1,y=1,width=4,height=4)],
                  links=[],entrances=[dict(destination='North Track',area='desk')],placements=[])
    scene = dict(schema_version=1,scene_id='office',location='Haven',description='A ferry office.',
                 ambient_light=True,objects=[],revision=1,layout=layout)
    bad = [dict(seat,**change) for change in [
        dict(untilHour=24),dict(validSeconds=60),dict(untilHour=None),dict(area='lost'),
        dict(capacity=0),dict(priceCp=True),dict(priceCp=0),dict(id='bad id'),dict(extra=1)]]
    for services in [None,{},[seat,seat],[seat]*17,[dict(ticket,validSeconds=0)],
                     [{k:v for k,v in seat.items() if k!='untilHour'}],*([b] for b in bad)]:
        layout['services'] = services
        draft.write_text(json.dumps(scene))
        before = digest(save)
        run('scene-prepare',save,draft,fail=True)
        assert digest(save)==before
    layout['services'] = [seat,ticket,dict(ticket,id='cargo',priceCp=11)]
    draft.write_text(json.dumps(scene))
    run('scene-prepare',save,draft)
    dm('act','begin','guest','start')
    run('npc-add',save,'one','Scout','Haven','guard')
    run('npc-side',save,'one','party')
    reject('unjoined','seat npc:one')
    dm('act','join','guest','recruit','one')
    reject('bad-roll','seat','--dice','1')
    assert not dm('resume')['passes']
    with ThreadPoolExecutor(2) as pool:
        orders = list(pool.map(lambda key: buy(key,'seat'), ['first','second']))
    assert sorted(o['service']['chargedCp'] for o in orders)==[0,10]
    assert 'capacity' in reject('taken','seat npc:one')
    assert buy('permit','ticket')['service']['expires']==86400
    assert dm('resume')['self']['cp']==20
    dm('act','midnight','guest','wait','1')
    assert not dm('checkpoint')['passes']
    assert buy('first','seat')==orders[0]
    assert not dm('resume')['passes']
    assert buy('later','seat npc:one')['service']==dict(id='seat',holder='Scout',issued=86400,
                                                        expires=172800,chargedCp=10)
    assert 'Insufficient' in reject('short','cargo')
    assert dm('resume')['self']['cp']==10
    dm('act','leave','guest','move','North Track')
    assert not dm('look','services')['offers']
    reject('remote','ticket')
    with sqlite3.connect(save) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(82,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()
        assert db.execute('SELECT count(*),sum(paid) FROM service_sale').fetchone()==(3,27)
print('Dated services, atomic rollback, concurrent replay, capacity and expiry passed.')
