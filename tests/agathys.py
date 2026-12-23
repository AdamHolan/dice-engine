"""Temporary HP, typed return damage, timing and save boundaries."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from spell_slots import look
from potions import grant

spell = 'armor-of-agathys'

def start(name, profile='dao-v4'):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(s, 'start', 'start', profile)
    return s

def guard(s, defense=None):
    run('npc-add', s, 'watch', 'Guard', 'Willowbank', 'guard')
    if defense:
        run('npc-defense', s, 'watch', 'cold', defense)
    spell_result(s, 'fight', 'fight', 'watch', 19, 1)

def dm(s, *args):
    return json.loads(run('dm', s, *args))

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = start('prior','dao-v3')
    play(s, 'deny', 'cast', spell, fail=True)
    s = start('replace')
    cmd = ('act', 'ward', 'worker', 'cast', spell)
    receipt = dm(s,*cmd)
    assert receipt == dm(s,*cmd) and receipt['ward']['temporaryHP'] == 10
    assert dm(s,'resume')['ward'] == dict(temporaryHP=10,seconds=3600,meleeCold=10)
    play(s, 'time', 'wait', '10')
    assert look(s)['temporary_seconds'] == 3000
    play(s, 'renew', 'cast', spell+'@2')
    assert look(s)['temporary_hp'] == 10 and look(s)['temporary_seconds'] == 3600
    play(s, 'empty', 'cast', spell, fail=True)
    play(s, 'rest', 'short-rest')
    assert 'ward' not in dm(s,'resume') and look(s)['spell_slots'][1] == 2
    s = start('break')
    guard(s,'resistance')
    spell_result(s, 'armor', 'cast', spell)
    d = spell_result(s, 'first', 'enemy-melee', '', 18, 5)['details']
    assert d['ward'] == dict(temporaryHP=4,absorbed=6,hits=1,cold=5), d['ward']
    assert look(s)['hp'] == 24
    play(s, 'pass', 'end-turn')
    d = spell_result(s, 'last', 'enemy-melee', '', 18, 6)['details']
    assert d['ward'] == dict(temporaryHP=0,absorbed=4,hits=1,cold=5)
    assert look(s)['hp'] == 21 and 'temporary_hp' not in look(s)
    play(s, 'pass2', 'end-turn')
    assert 'ward' not in spell_result(s,'plain','enemy-melee','',18,1)['details']
    print('Agathys replacement, replay, expiry, resistance and overflow passed')
    s = start('opportunity')
    play(s,'prep','cast',spell)
    guard(s)
    d = spell_result(s,'run','step','1,4',15,2)['details']
    assert d['ward'] == dict(temporaryHP=7,absorbed=3,hits=1,cold=10)
    s = start('concentration')
    play(s,'prep','cast',spell)
    guard(s)
    play(s,'curse','cast','hex dex watch')
    play(s,'illegal','cast',spell,fail=True)
    play(s,'done','end-turn')
    play(s,'hit','enemy-melee','--dice','18','2',fail=True)
    assert look(s)['temporary_hp'] == 10
    d = spell_result(s,'hit','enemy-melee','',18,2,1)['details']
    assert d['ward']['cold'] == 10 and not look(s)['concentration']
    play(s,'again','end-turn')
    d = spell_result(s,'miss','enemy-melee','',1)['details']
    assert 'ward' not in d and look(s)['temporary_hp'] == 7
    play(s,'another','end-turn')
    d = spell_result(s,'kill','enemy-melee','',18,1)['details']
    assert d['ward']['cold'] == 10 and not look(s)['actors']
    s = start('magic')
    play(s,'prep','cast',spell)
    run('npc-add',s,'mage','Wizard','Willowbank','archmage','99','2','1')
    spell_result(s,'fight','fight','mage',19,1)
    d = spell_result(s,'counter','cast',spell)['details']
    assert d['countered'] and look(s)['temporary_hp'] == 10
    d = spell_result(s,'missiles','enemy-cast','magic-missile',1,1,1)['details']
    assert d['ward'] == dict(temporaryHP=4,absorbed=6,hits=0,cold=0)
    play(s,'wait','end-turn')
    d = spell_result(s,'shock','enemy-cast','shocking-grasp',18,1,1,1,1)['details']
    assert d['ward'] == dict(temporaryHP=0,absorbed=4,hits=1,cold=10), d['ward']
    s = start('upgrade','dao-v3')
    with sqlite3.connect(s) as db:
        db.executescript('DROP TABLE temporary_hp; PRAGMA user_version=61;')
    play(s,'upgrade','wait','1')
    assert 'temporary_hp' not in look(s)
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone() == (81,)
    print('Agathys reactions, concentration, defeat, spells and upgrade passed')
    s = start('healing')
    grant(s,'potion','Potion of Healing')
    with sqlite3.connect(s) as db:
        db.execute('UPDATE play_state SET hp=16 WHERE id=1')
    play(s,'prep','cast',spell)
    guard(s)
    play(s,'end','end-turn')
    spell_result(s,'hit','enemy-melee','',18,2)
    spell_result(s,'drink','drink','Potion of Healing',2,2)
    assert look(s)['hp'] == 22 and look(s)['temporary_hp'] == 7
    s = start('clock')
    play(s,'prep','cast',spell)
    for i in range(5):
        play(s,f'time-{i}','wait','10')
    play(s,'near','wait','9')
    assert look(s)['temporary_seconds'] == 60
    play(s,'expiry','wait','1')
    assert 'temporary_hp' not in look(s)
    print('Healing and exact clock expiry passed')
