"""Independent party movement on the existing pinned millrace map."""
import json
from pathlib import Path
import sqlite3
import tempfile

from smoke import run, BUNDLE, digest
from scenes import MILL, WASH, scene
from willowbank import play
from spell_slots import look
from healing import spell_result

imp = 'npc:chain-spirit'
scout = 'npc:scout'


def observe(who):
    before = digest(s)
    result = json.loads(run('dm',s,'observe',who))
    assert digest(s)==before
    return result


def move(key, who, area, fail=False):
    before = digest(s)
    result = play(s,key,'scout',who+' '+area,fail=fail)
    if fail:
        assert digest(s)==before
    return result


def setup(name):
    save = root / (name+'.sqlite')
    run('init', save, BUNDLE)
    run('actor-add', save, 'worker','Trial','3','18','14','14','8','12','18','deception')
    play(save,'start','start','dao-v9')
    play(save,'summon','ritual','find-familiar')
    run('scene-prepare',save,MILL)
    play(save,'road','move','South Road')
    for actor in ('watch','scout'):
        run('npc-add',save,actor,actor,'South Road','guard')
    run('npc-side',save,'scout','party')
    return save


with tempfile.TemporaryDirectory() as folder:
    root=Path(folder)
    s=setup('travel')
    play(s,'deny','recruit','chain-spirit',fail=True)
    play(s,'join','recruit','scout')
    play(s,'clear','shift-prop','timber 9,5','--dice','18')
    play(s,'walk','approach','side-channel')
    assert observe(scout)==observe('player')
    move('separate',scout,'inspection-nook')
    assert 'Travel order: stay' in run('npc',s,'scout')
    play(s,'remote','follow','scout',fail=True)
    play(s,'meet','approach','inspection-nook')
    play(s,'again','follow','scout')
    play(s,'together','approach','side-channel')
    assert observe(scout)==observe('player')
    play(s,'stay','stay','scout')
    play(s,'home','approach','covered-walk')
    assert observe(scout)['area']=='side-channel'
    play(s,'dismiss','dismiss','scout',fail=True)
    s=setup('first')
    assert observe('player')==observe(imp)==observe(scout)==dict(area='covered-walk',routes=[])
    for actor in (imp,scout,'npc:watch','npc:missing'):
        move('blocked',actor,'side-channel',True)
    play(s,'clear','shift-prop','timber 9,5','--dice','18')
    move('enemy','npc:watch','side-channel',True)
    move('skip',imp,'inspection-nook',True)
    before=look(s)['seconds']
    cmd=('dm',s,'act','forward','worker','scout',imp+' side-channel')
    assert run(*cmd)==run(*cmd)
    assert look(s)['seconds']==before+6
    assert observe(imp)==dict(area='side-channel',routes=['covered-walk','inspection-nook'])
    assert look(s)['familiar']=='away'
    assert observe('player')==observe(scout)==dict(area='covered-walk',routes=['side-channel'])
    play(s,'far','order-familiar','follow',fail=True)
    play(s,'close','shift-prop','timber 9,4','--dice','18')
    move('closed',imp,'covered-walk',True)
    assert observe(imp)['routes']==['inspection-nook']
    move('nook',imp,'inspection-nook')
    play(s,'open','shift-prop','timber 9,5','--dice','18')
    move('side',scout,'side-channel')
    assert scene(s)['area']=='covered-walk'
    assert observe(imp)['area']=='inspection-nook'
    assert observe(scout)['area']=='side-channel'
    spell_result(s,'fight','fight','watch,chain-spirit,scout',20,1,2,3)
    actors={a['id']:(a['x'],a['y']) for a in look(s)['actors']}
    assert actors['worker']==(1,4)
    assert actors['chain-spirit'][0]>=11 and actors['chain-spirit'][1]>=7,actors
    assert actors['scout'][0]>=11 and 3<=actors['scout'][1]<=6,actors
    move('combat',scout,'inspection-nook',True)
    play(s,'leave','withdraw','Willowbank')
    assert look(s)['familiar']=='away'
    play(s,'return','move','South Road')
    assert observe(imp)['area']=='inspection-nook'
    assert observe(scout)['area']=='side-channel'
    move('back',imp,'side-channel')
    move('home',imp,'covered-walk')
    play(s,'follow','order-familiar','follow')
    play(s,'together','approach','side-channel')
    assert observe(imp)==observe('player')==observe(scout)
    play(s,'stay','order-familiar','stay')
    play(s,'walk','approach','inspection-nook')
    assert observe(imp)['area']=='side-channel'
    play(s,'hide','dismiss-familiar')
    run('dm',s,'observe',imp,fail=True)
    play(s,'recall','recall-familiar')
    assert observe(imp)==observe('player')
    assert observe(scout)['area']=='side-channel'
    with sqlite3.connect(s) as db:
        assert not db.execute('PRAGMA foreign_key_check').fetchall()
    print('Scouting, live routes, separation, tactical placement, reentry and reunion passed')

    s=setup('crossing')
    with sqlite3.connect(s) as db:
        db.executescript('DROP TRIGGER scout_depart; DROP TABLE scout_position; PRAGMA user_version=68;')
    assert scene(s)['area']=='covered-walk'
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(81,)
    play(s,'clear','shift-prop','timber 9,5','--dice','18')
    play(s,'abort','scout',imp+' side-channel','--dice','1',fail=True)
    assert observe(imp)==observe('player') and 'following' in look(s)['familiar']
    move('side',imp,'side-channel')
    move('nook',imp,'inspection-nook')
    spell_result(s,'fight','fight','watch,chain-spirit',15,1,20)
    play(s,'step','familiar-step','12,6')
    play(s,'done','npc-turn')
    play(s,'leave','withdraw','Willowbank')
    play(s,'return','move','South Road')
    assert observe(imp)['area']=='side-channel'
    spell_result(s,'refight','fight','watch,chain-spirit',15,1,20)
    spirit=next(a for a in look(s)['actors'] if a['id']=='chain-spirit')
    assert (spirit['x'],spirit['y'])==(12,6)
    print('v68 upgrade, rollback, combat crossing and exact square recovery passed')

    s=setup('witness')
    play(s,'clear','shift-prop','timber 9,5','--dice','18')
    move('side',scout,'side-channel')
    spell_result(s,'fight','fight','watch',20,1)
    with sqlite3.connect(s) as db:
        assert not db.execute("SELECT 1 FROM witness_report WHERE witness='scout'").fetchall()
    play(s,'leave','withdraw','Willowbank')
    play(s,'return','move','South Road')
    run('npc-schedule',s,'scout','Willowbank','0')
    run('dm',s,'observe',scout,fail=True)
    play(s,'wait','wait','5')
    with sqlite3.connect(s) as db:
        assert not db.execute("SELECT 1 FROM scout_position WHERE npc='scout'").fetchall()
    print('Absent witness and world travel cleanup passed')

    s=setup('washhouse')
    run('scene-prepare',s,WASH)
    play(s,'back','move','Willowbank')
    play(s,'wash','move','Willowbank Cookhouse')
    assert observe(imp)==dict(area='wash-floor',routes=[])
    move('blocked',imp,'linen-store',True)
    play(s,'shift','shift-prop','cabinet')
    move('store',imp,'linen-store')
    assert observe(imp)==dict(area='linen-store',routes=['wash-floor'])
    assert observe('player')['area']=='wash-floor'
    play(s,'meet','approach','linen-store')
    assert observe('player')==observe(imp) and 'staying' in look(s)['familiar']
    print('Non-tactical washhouse traversal and reunion passed')
