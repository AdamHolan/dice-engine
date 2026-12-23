"""Chain reaction attacks and transactional resource use on disposable saves."""
import json
import sqlite3
import tempfile
from pathlib import Path
from clouds import position
from conditions import actor_view
from healing import spell_result
from smoke import run, BUNDLE
from willowbank import play

spirit = 'chain-spirit'


def setup(name, profile='dao-v11', initiative=(20,12,1), mage=False):
    s = root / (name+'.sqlite')
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','deception')
    play(s,'start','start',profile)
    play(s,'summon','ritual','find-familiar')
    if mage:
        run('npc-add',s,'watch','Watch','Willowbank','archmage','99','1','0')
    else:
        run('npc-add',s,'watch','Watch','Willowbank','guard')
    spell_result(s,'fight','fight','watch,chain-spirit',*initiative)
    position(s,spirit,5,4)
    return s


def ready(s):
    return actor_view(s,spirit)['reaction_available']


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = setup('legacy','dao-v10')
    play(s,'deny','chain-attack','watch',fail=True)
    s = setup('strike')
    for bad in ('','player:worker','npc:chain-spirit','missing'):
        play(s,'deny','chain-attack',bad,fail=True)
    position(s,spirit,8,4)
    play(s,'deny','chain-attack','watch',fail=True)
    position(s,spirit,5,4)
    play(s,'rollback','chain-attack','watch','--dice','18','2','1','2','2','2','1',fail=True)
    assert ready(s)
    cmd = ('dm',s,'act','sting','worker','chain-attack','npc:watch','--dice','18','1','20','1','2','2')
    receipt = json.loads(run(*cmd))
    assert receipt == json.loads(run(*cmd))
    assert receipt['chain']==dict(reactionSpent=True,hit=True,critical=False,damage=6),receipt
    assert not ready(s) and actor_view(s,'worker')['reaction_available']
    play(s,'twice','chain-attack','watch',fail=True)
    spell_result(s,'guard','npc-melee','player:worker',1)
    assert ready(s)
    play(s,'free','npc-melee','watch',fail=True)
    play(s,'help','npc-help','player:worker npc:watch')
    miss = spell_result(s,'miss','chain-attack','watch',1)['details']
    assert not miss['melee']['hit'] and not ready(s)
    print('Chain grant, reach, rollback, DM replay, reaction refresh and action economy passed')

    s = setup('critical')
    run('npc-defense',s,'watch','piercing','resistance')
    run('npc-defense',s,'watch','poison','immunity')
    result = spell_result(s,'critical','chain-attack','watch',20,3,2,1,6,6,6)['details']
    assert result['melee']['critical'] and result['melee']['damage']==4,result
    assert result['chain']['poison']==0 and not result['chain']['saved']
    s = setup('spent')
    with sqlite3.connect(s) as db:
        db.execute('UPDATE encounter_fighter SET reaction=0 WHERE npc_id=?',(spirit,))
    play(s,'spent','chain-attack','watch',fail=True)
    s = setup('disengaged')
    play(s,'leave','disengage')
    play(s,'spent','chain-attack','watch',fail=True)
    assert ready(s)
    s = setup('poison')
    result = spell_result(s,'strike','chain-attack','watch',18,2,1,1,1,1)['details']
    assert result['chain']['poison']==3 and result['melee']['damage']==8
    print('Chain critical, typed defenses, unavailable reaction and poison failure passed')

    s = setup('shock',initiative=(12,20,1),mage=True)
    spell_result(s,'shock','enemy-cast','shocking-grasp npc:chain-spirit',18,1,1,1,1)
    assert actor_view(s,spirit)['shocked'] and not ready(s)
    play(s,'deny','chain-attack','watch',fail=True)
    play(s,'wait','end-turn')
    assert ready(s)
    print('Shocking Grasp blocks the granted reaction until the familiar turn')

    s = setup('fog',initiative=(12,20,1),mage=True)
    spell_result(s,'fog','enemy-cast','fog-cloud 5,4')
    play(s,'pass','end-turn')
    play(s,'finish','npc-turn')
    spell_result(s,'vanish','npc-hide','',18)
    play(s,'deny','chain-attack','watch',fail=True)
    assert ready(s)
    print('Target hidden from the familiar cannot be selected by ID')
