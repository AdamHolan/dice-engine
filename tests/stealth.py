"""Tactical observation history, Hide, and target selection across processes."""
import json
import sqlite3
import tempfile
from pathlib import Path
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from conditions import actor_view
from clouds import position
from terrain import place


def setup(name, pair=False, mage=False):
    s = root / (name+'.sqlite')
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','stealth')
    play(s,'start','start','dao-v10')
    if mage:
        run('npc-add',s,'watch','Watch','Willowbank','archmage','99','2','0')
    else:
        run('npc-add',s,'watch','Watch','Willowbank','guard')
    if pair:
        run('npc-add',s,'scout','Scout','Willowbank','guard')
        spell_result(s,'fight','fight','watch,scout',20,5,1)
    else:
        spell_result(s,'fight','fight','watch',20,1)
    return s


def eye(s):
    return json.loads(run('dm',s,'observe','npc:watch'))


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = setup('veil')
    play(s,'deny','hide',fail=True)
    play(s,'veil','cast','invisibility')
    spell_result(s,'blind','npc-melee','player:worker',19,1)
    play(s,'walk','step','2,4')
    memory = eye(s)
    assert memory['visible']==[] and memory['lastSeen']==[{'at':[3,4],'round':1}], memory
    cmd = ('dm',s,'act','quiet','worker','hide','--dice','18')
    receipt = json.loads(run(*cmd))
    assert receipt==json.loads(run(*cmd)) and receipt['stealthTotal']==22, receipt
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    play(s,'deny-hit','npc-melee','player:worker',fail=True)
    play(s,'wait','npc-turn')
    assert actor_view(s,'watch')['x']==4 and eye(s)['lastSeen']==memory['lastSeen']
    play(s,'end','end-concentration')
    assert 'hiddenFromSeats' not in actor_view(s,'worker')
    assert 'lastSeen' not in eye(s) and eye(s)['visible']
    s = setup('adjacent')
    play(s,'veil','cast','invisibility')
    spell_result(s,'blind','npc-melee','player:worker',19,1)
    spell_result(s,'fail','hide','',1)
    assert 'hiddenFromSeats' not in actor_view(s,'worker')
    spell_result(s,'again','npc-melee','player:worker',19,1)
    spell_result(s,'retry','hide','',18)
    assert 'unknown' in play(s,'deny','npc-melee','player:worker',fail=True)
    play(s,'wait','npc-turn')
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    spell_result(s,'miss','attack','watch',1,1)
    assert 'hiddenFromSeats' not in actor_view(s,'worker')

    s = setup('partial',True)
    position(s,'watch',8,4)
    position(s,'scout',3,5)
    place(s,5,4,'wall')
    spell_result(s,'quiet','hide','',18)
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    spell_result(s,'return','npc-hide','',18)
    assert actor_view(s,'watch')['hiddenFromSeats']==1
    play(s,'skip','npc-turn','--dice','1')
    play(s,'deny-hit','shoot','watch',fail=True)
    spell_result(s,'miss','attack','scout',1)
    assert 'hiddenFromSeats' not in actor_view(s,'worker')
    with sqlite3.connect(s) as db:
        db.executescript('DROP TABLE encounter_track; PRAGMA user_version=69;')
    actor_view(s,"worker")
    assert 'lastSeen' not in eye(s)
    print('Hide, blind attacks, observer memory, replay, selective detection and migration passed')

    s = setup('search',mage=True)
    play(s,'veil','cast','invisibility')
    spell_result(s,'blind','npc-melee','player:worker',19,1)
    spell_result(s,'hide','hide','',11)
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    play(s,'bad','npc-search','player:worker',fail=True)
    play(s,'wrong','search',fail=True)
    spell_result(s,'tie','npc-search','',15)
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    assert 'located' not in eye(s)
    play(s,'walk','step','2,4')
    play(s,'done','end-turn')
    cmd = ('dm',s,'act','listen','worker','npc-search','--dice','16')
    receipt = json.loads(run(*cmd))
    assert receipt==json.loads(run(*cmd)) and 'searchResult' not in receipt,receipt
    assert 'hiddenFromSeats' not in actor_view(s,'worker')
    memory = eye(s)
    assert memory['visible']==[] and memory['located']==[[2,4]],memory
    assert memory['lastSeen']==[{'at':[3,4],'round':1}]
    play(s,'back','step','3,4')
    play(s,'pass','end-turn')
    play(s,'missiles','enemy-cast','magic-missile',fail=True)
    assert 'visible target' in play(s,'hold','enemy-cast','hold-person',fail=True)
    run('dm',s,'sight','invalid','npc:watch','3,4',fail=True)
    spell_result(s,'located-blind','npc-melee','player:worker',19,1)
    spell_result(s,'again-hide','hide','',11)
    assert 'located' not in eye(s)
    with sqlite3.connect(s) as db:
        db.executescript('ALTER TABLE encounter_track DROP COLUMN located;'
                         'ALTER TABLE encounter_track DROP COLUMN stealth_total; PRAGMA user_version=70;')
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    spell_result(s,'legacy','npc-search','',11)
    assert eye(s)['located']==[[3,4]]
    print('Search tie, retry, independent location, blind strike, re-hide and schema 70 upgrade passed')

    s = setup('wall-search')
    position(s,'watch',8,4)
    place(s,5,4,'wall')
    play(s,'pass','end-turn')
    spell_result(s,'hide','npc-hide','',12)
    result = json.loads(run('dm',s,'act','listen','worker','search','--dice','20'))
    assert result['searchResult']=={'total':21,'located':[]},result
    assert actor_view(s,'watch')['hiddenFromSeats']==1
    print('Solid obstruction prevents Search from finding a hidden guard')
