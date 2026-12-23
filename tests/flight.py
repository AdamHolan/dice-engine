"""Bounded flight, independent invisibility and Chain interaction."""
import json
import sqlite3
from pathlib import Path
import tempfile
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from conditions import actor_view
from clouds import position
from spell_slots import look
from terrain import place

imp = 'chain-spirit'


def setup(name, profile='dao-v12'):
    s = root/(name+'.sqlite')
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','18' if name=='scout' else '8','14','14','8','12','18','stealth')
    play(s,'start','start',profile)
    play(s,'call','ritual','find-familiar')
    run('npc-add',s,'watch','Watch','Willowbank','guard')
    return s


def fight(s,*rolls):
    spell_result(s,'fight','fight','watch,chain-spirit',*rolls)


def eye(s):
    return json.loads(run('dm',s,'observe','npc:'+imp))


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = setup('old','dao-v11')
    play(s,'bad','familiar-vanish',fail=True)
    fight(s,15,1,20)
    play(s,'bad','familiar-fly','6,3',fail=True)
    play(s,'bad','familiar-vanish',fail=True)
    s = setup('flight')
    play(s,'veil','cast','invisibility')
    cmd = ('dm',s,'act','imp-veil','worker','familiar-vanish')
    receipt = json.loads(run(*cmd))
    assert receipt==json.loads(run(*cmd)) and 'invisible' in receipt['familiar'], receipt
    assert look(s)['concentration']=='Invisibility'
    fight(s,15,1,20)
    assert eye(s)['invisible'] and eye(s)['flyFeet']==40 and eye(s)['walkFeet']==20
    assert not actor_view(s,imp)['visible_to_player']
    play(s,'extra','familiar-vanish',fail=True)
    play(s,'walk','familiar-step','6,3')
    assert eye(s)['flyFeet']==35 and eye(s)['walkFeet']==15,eye(s)
    play(s,'far','familiar-step','10,3',fail=True)
    play(s,'fly','familiar-fly','10,3')
    assert eye(s)['walkFeet']==0 and eye(s)['flyFeet']==15,eye(s)
    assert actor_view(s,'watch')['reaction_available']
    play(s,'bad','familiar-fly','14,3',fail=True)
    play(s,'last','familiar-fly','13,3')
    assert eye(s)['flyFeet']==0
    print('Legacy isolation, independent veils, saved mixed movement and reaction avoidance passed')

    s = setup('attack')
    fight(s,15,1,20)
    play(s,'vanish','familiar-vanish')
    play(s,'deny','familiar-fly','6,3',fail=True)
    assert eye(s)['invisible']
    result = spell_result(s,'attack','chain-attack','watch',1,18,1,20,1,1,1)
    assert result['details']['melee']['hit'] and not eye(s)['invisible']
    assert actor_view(s,imp)['visible_to_player']
    print('Invisibility uses the imp action and grants opening advantage before reveal')

    for roll in (1,20):
        s = setup('hurt'+str(roll))
        play(s,'vanish','familiar-vanish')
        fight(s,12,20,1)
        spell_result(s,'hit','npc-melee','npc:'+imp,18,17,2,roll)
        assert eye(s)['invisible']==(roll==20)
    print('Independent concentration succeeds and fails on damage')

    s = setup('surface')
    fight(s,20,1,14)
    position(s,'watch',14,4)
    position(s,imp,5,4)
    spell_result(s,'spikes','cast','spike-growth 7,4')
    play(s,'flight','familiar-fly','12,4')
    assert '10/10' in look(s)['familiar']
    spell_result(s,'land','familiar-fly','11,4',1,1)
    assert '8/10' in look(s)['familiar']
    print('Flight crosses Spike Growth and landing resolves normal ground damage')

    s = setup('visible')
    fight(s,15,1,20)
    place(s,7,3,'wall')
    play(s,'wall','familiar-fly','7,3',fail=True)
    play(s,'occupied','familiar-fly','4,4',fail=True)
    spell_result(s,'exit','familiar-fly','8,3',1)
    assert not actor_view(s,'watch')['reaction_available']
    print('Visible flight respects blockers, occupancy and opportunity attacks')

    s = setup('scout')
    from scenes import MILL
    run('scene-prepare',s,MILL)
    play(s,'road','move','South Road')
    play(s,'vanish','familiar-vanish')
    play(s,'closed','scout','npc:chain-spirit side-channel',fail=True)
    play(s,'clear','shift-prop','timber 9,5','--dice','20')
    play(s,'away','scout','npc:chain-spirit side-channel')
    assert look(s)['familiar']=='away'
    play(s,'back','scout','npc:chain-spirit covered-walk')
    assert 'invisible' in look(s)['familiar']
    play(s,'dismiss','dismiss-familiar')
    play(s,'recall','recall-familiar')
    assert 'invisible' not in look(s)['familiar']
    print('Invisible scout keeps its own position and dismissal clears concentration')

    s = setup('upgrade','dao-v11')
    fight(s,15,1,20)
    with sqlite3.connect(s) as db:
        db.executescript('ALTER TABLE familiar_bond DROP COLUMN invisible;'
                         'ALTER TABLE encounter_fighter DROP COLUMN extra_movement; PRAGMA user_version=71;')
    assert actor_view(s,imp)['movement_feet']==20
    assert actor_view(s,imp)['visible_to_player']
    play(s,'locked','familiar-fly','6,3',fail=True)
    print('Schema 71 upgrades without granting flight or invisibility')

    s = setup('web')
    run('npc-add',s,'mage','Weaver','Willowbank','archmage','99','0','0')
    spell_result(s,'fight','fight','mage,chain-spirit',1,20,12)
    position(s,'mage',14,4)
    position(s,imp,5,4)
    spell_result(s,'web','enemy-cast','web 9,4')
    spell_result(s,'caught','familiar-fly','9,4',1)
    assert actor_view(s,imp)['restrained'] and eye(s)['flyFeet']==0
    play(s,'leave','familiar-fly','6,4',fail=True)
    print('Web catches a flying familiar and stops the path')

    s = setup('miss')
    play(s,'vanish','familiar-vanish')
    fight(s,20,10,1)
    spell_result(s,'miss','chain-attack','watch',1,1)
    assert not eye(s)['invisible']
    print('A missed Chain strike reveals the imp')
