"""M15. Hidden details in pinned scenes, timed investigation and selective reporting."""
from pathlib import Path
import json
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE, run
from scenes import MILL

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from rehearsal import Rehearsal

WORLD=ROOT/'fixtures/independent.odm.workshop'
MAP=ROOT/'fixtures/discovery.json'
DOC=json.loads(MAP.read_text())
LEAD,CATCH=[x['detail'] for x in DOC['layout']['discoveries']]
PIP='npc:pip'


def setup(name,draft=DOC,period=None,second=False):
    t=Rehearsal(BIN,root/(name+'.sqlite'),'guest')
    world=json.loads(WORLD.read_text())
    if period:
        world['treedaleExpedition']=dict(turnSeconds=period,checkEvery=1,die=6,routes=[],
                                        areas={'North Track':False},pool=['visitor'])
    path=root/(name+'.json')
    path.write_text(json.dumps(world))
    t.run('init',path)
    path.write_text(json.dumps(draft))
    t.run('scene-prepare',path)
    assert json.loads(t.run('scene-draft','north-weighhouse'))==draft
    if second:
        # Another branch office has the same layout and prop IDs.
        office=json.loads(MAP.read_text())
        office.update(scene_id='haven-office',location='Haven',revision=2)
        office['layout']['entrances'][0]['destination']='North Track'
        office['layout']['discoveries']=[]
        path.write_text(json.dumps(office))
        t.run('scene-prepare',path)
    t.run('actor-add','guest','Walker','1','14','14','16','14','10','10','investigation')
    t.act('start','start')
    t.act('go','move','North Track')
    t.run('npc-add','pip','Pip','North Track','guard')
    t.run('npc-side','pip','party')
    return t


def search(t,key,who,prop,*faces):
    return t.act(key,'investigate',who+' prop:'+prop,'--dice',*map(str,faces))


def reject(t,who,prop,key='bad'):
    t.run('dm','act',key,t.actor,'investigate',who+' prop:'+prop,'--dice','20',fail=True)


def public(t):
    return [t.state(),t.dm('look','surroundings'),t.dm('survey','player'),
            t.dm('facts','player'),t.dm('journal','player')]


def validation():
    db=root/'reject.sqlite'
    run('init',db,WORLD)
    good=DOC['layout']['discoveries'][0]
    for bad in [None,{},[good,good],[{}],['oops'],*[ [dict(good,**p)] for p in [
        dict(object='ghost'),dict(dc=True),dict(dc=31),dict(dc=0),dict(detail=' '),
        dict(detail='x'*256),dict(detail='a\0b'),dict(extra='bad')]]]:
        path=root/'bad.json'
        path.write_text(json.dumps(dict(DOC,layout=dict(DOC['layout'],discoveries=bad))))
        run('scene-prepare',db,path,fail=True)
    run('scene-prepare',db,MAP)


def secrets():
    t=setup('secret')
    assert not any(s in str(public(t)) for s in (LEAD,CATCH,'discoveries'))
    assert LEAD not in str(t.act('look','examine-prop','scale'))
    reject(t,'player','post')
    reject(t,'npc:ghost','scale')
    reject(t,'player','unknown')
    t.run('npc-add','wren','Wren','North Track','guard')
    t.run('npc-side','wren','party')
    t.act('apart','scout','npc:pip bay')
    reject(t,PIP,'scale')
    assert CATCH not in str(t.dm('survey',PIP))
    shadow=Rehearsal(BIN,root/'shadow.sqlite','guest')
    shadow.save.write_bytes(t.save.read_bytes())
    miss=search(shadow,'inspect',PIP,'post',11)
    assert not shadow.dm('facts',PIP)
    hit=search(t,'inspect',PIP,'post',12)
    assert hit==miss and hit['elapsed']==600
    assert public(t)==public(shadow)
    assert CATCH not in str(public(t))
    assert t.dm('facts',PIP)[0]['value']['discovery']==CATCH
    assert t.dm('facts','gm')[0]['fact']['evidence']['total']==12
    assert not t.dm('facts','npc:wren')
    t.run('dm','report','pretend','npc:wren','inspect',fail=True)
    t.run('dm','report','share',PIP,'inspect',fail=True)
    t.run('dm','relay','share',PIP,'inspect',fail=True)
    t.act('meet','approach','bay')
    assert CATCH not in str(public(t))
    share=('report','share',PIP,'inspect')
    assert t.dm(*share)==t.dm(*share)==t.dm('receipt','share')
    report=t.state()['surroundings']['observations']['share']['reported']
    assert not t.dm('facts','npc:wren')
    assert report['discovery']==CATCH and report['area']=='bay'
    assert 'dc' not in report and 'total' not in report
    t.act('door','approach','hall')
    t.act('out','move','Haven')
    assert CATCH not in str(t.state())
    assert hit==search(t,'inspect',PIP,'post',12)
    t.act('back','move','North Track')
    assert t.state()['surroundings']['observations']['share']['reported']==report
    assert not t.state()['lastSight']
    assert LEAD not in str(public(t))


def player():
    t=setup('player')
    plain=Rehearsal(BIN,root/'blank.sqlite','guest')
    plain.save.write_bytes(t.save.read_bytes())
    assert search(t,'miss','player','scale',9)==search(plain,'miss','player','counter',9)
    assert not t.dm('facts','player')
    with sqlite3.connect(t.save) as db:
        db.execute("CREATE TRIGGER stop BEFORE INSERT ON dm_receipt BEGIN SELECT RAISE(ABORT,'blocked'); END")
    reject(t,'player','scale','find')
    with sqlite3.connect(t.save) as db:
        db.execute('DROP TRIGGER stop')
    found=search(t,'find','player','scale',10)
    assert found['investigationTotal']==14 and found['finding']['discovery']==LEAD
    assert not t.dm('facts',PIP)
    reject(t,'player','counter','find')
    assert 'finding' not in search(t,'repeat','player','scale',20)
    assert len(t.dm('facts','player'))==1
    t.act('out','move','Haven')
    assert LEAD not in str(t.state())
    t.act('return','move','North Track')
    assert t.state()['surroundings']['observations']['find']==found['finding']
    t=setup('scheduled')
    t.run('npc-schedule','pip','Haven','120')
    reject(t,PIP,'scale')
    t=setup('dark',dict(DOC,ambient_light=False))
    reject(t,PIP,'scale')
    reject(t,'player','scale')


def clock():
    t=setup('clock',period=300)
    stop=search(t,'stop','player','scale',1)
    assert stop['interrupted'] and stop['elapsed']==300 and 'investigationTotal' not in stop
    assert not t.dm('facts') and 'visitor' not in str(stop)
    assert search(t,'again','player','scale',6,6,10)['finding']['discovery']==LEAD
    t=setup('rollback',period=600)
    # A missing skill face at an exact clock tie must undo the earlier draw too.
    t.run('dm','act','bad','guest','investigate','player prop:scale','--dice','1',fail=True)
    assert t.dm('expedition')['remaining']==1 and not t.dm('facts')
    t=setup('tie',period=600)
    result=search(t,'tie','player','scale',1,10)
    assert result['elapsed']==600 and result['finding']['discovery']==LEAD
    assert t.dm('expedition','tie')['checks'][0]['group']=='visitor'


def delayed():
    t=setup('delayed',second=True)
    t.act('hire','recruit','pip')
    search(t,'private',PIP,'scale',15)
    t.act('leave','move','Haven')
    t.dm('report','later',PIP,'private')
    assert LEAD in str(t.dm('facts','player'))
    assert LEAD not in str(t.state())
    assert 'finding' not in search(t,'other','player','scale',20)
    t.act('return','move','North Track')
    assert t.state()['surroundings']['observations']['later']['reported']['discovery']==LEAD


def familiar():
    t=Rehearsal(BIN,root/'mill.sqlite','worker')
    doc=json.loads(MILL.read_text())
    clue='An old flood line runs beneath the paint.'
    doc['layout']['discoveries']=[dict(object='gauge',dc=10,detail=clue)]
    path=root/'mill.json'
    path.write_text(json.dumps(doc))
    t.run('init',BUNDLE)
    t.run('actor-add','worker','Trial','3','18','14','14','8','12','18','deception')
    t.act('start','start','dao-v9')
    t.act('summon','ritual','find-familiar')
    t.run('scene-prepare',path)
    t.act('go','move','South Road')
    t.act('clear','shift-prop','timber 9,5','--dice','18')
    imp='npc:chain-spirit'
    t.act('fly','scout',imp+' side-channel')
    search(t,'line',imp,'gauge',20)
    assert clue in str(t.dm('facts',imp))
    assert clue not in str(t.act('eyes','share-senses'))+str(public(t))
    t.dm('relay','news',imp,'line')
    assert clue in str(t.state()) and 'telepathy' in str(t.dm('facts','gm'))


with tempfile.TemporaryDirectory() as temp:
    root=Path(temp)
    validation()
    secrets()
    player()
    clock()
    delayed()
    familiar()
print('Concealed details, observer privacy, reporting, return, timing and familiar relay passed.')
