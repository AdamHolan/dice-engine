"""Optional, vessel-bound own-turn damage through shared player strikes."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from spell_slots import look
from hazards import add_mage


def start(name, profile='dao-v7'):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(s,'start','start',profile)
    return s


def dm(s,*args):
    return json.loads(run('dm',s,*args))


def used(s):
    with sqlite3.connect(s) as db:
        return db.execute('SELECT wrath_used FROM encounter').fetchone()[0]


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    blast = 'eldritch-blast wrath push5 mage'
    s = start('old','dao-v6')
    add_mage(s,9)
    play(s,'no','cast',blast,fail=True)
    assert 'wrath_ready' not in look(s)
    s = start('stack')
    assert dm(s,'resume')['vesselCarried'] and not look(s)['wrath_ready']
    play(s,'start','start','dao-v7')
    with sqlite3.connect(s) as db:
        assert db.execute('SELECT quantity FROM inventory WHERE name=?',("Genie's Vessel",)).fetchone() == (1,)
    add_mage(s,9)
    assert dm(s,'look','self')['wrathReady']
    play(s,'mark','cast','hex dex mage')
    play(s,'failed','cast',blast,'--dice','19','10',fail=True)
    assert not used(s) and look(s)['wrath_ready']
    def strike():
        return spell_result(s,'blast','cast',blast,19,10,6)['details']
    d = strike()
    assert d == strike() and d['wrath'] == dict(type='bludgeoning',raw=2,damage=2)
    assert d['mark_damage']['necrotic'] == 6
    assert d['spell_attacks']['attacks'][0]['damage'] == 22
    assert d['forced_moves'][0]['moved_feet'] == 5
    assert used(s) and not look(s)['wrath_ready']
    play(s,'wait','enemy-turn')
    assert not used(s) and look(s)['wrath_ready']
    d = spell_result(s,'miss','cast',blast,1)['details']
    assert 'wrath' not in d and not used(s)
    play(s,'next','enemy-turn')
    d = spell_result(s,'plain','cast','eldritch-blast mage',19,10,6)['details']
    assert 'wrath' not in d and d['spell_attacks']['attacks'][0]['damage'] == 20
    print('Vessel, opt-in hits, Hex, push, misses, replay and turn reset passed')

    s = start('defenses')
    add_mage(s,9)
    for kind, defense in [('bludgeoning','resistance'),('necrotic','immunity'),('force','vulnerability')]:
        run('npc-defense',s,'mage',kind,defense)
    play(s,'mark','cast','hex int mage')
    d = spell_result(s,'critical','cast','eldritch-blast push5 wrath mage',20,5,6,2,4)['details']
    assert d['wrath'] == dict(type='bludgeoning',raw=2,damage=1)
    assert d['mark_damage'] == dict(raw=6,necrotic=0)
    assert d['spell_attacks']['attacks'][0]['damage'] == 31
    play(s,'pass','enemy-turn')
    run('npc-defense',s,'mage','bludgeoning','immunity')
    d = spell_result(s,'arrow','shoot','wrath mage',19,4,2)['details']
    assert d['wrath']['damage'] == 0 and used(s)
    print('Three independent defenses, critical and weapon reuse passed')

    s = start('removed')
    play(s,'remove','remove-item',"Genie's Vessel")
    add_mage(s,9)
    assert not dm(s,'resume')['vesselCarried'] and not look(s)['wrath_ready']
    play(s,'fail','cast',blast,fail=True)
    spell_result(s,'normal','cast','eldritch-blast mage',19,4)

    s = start('chat')
    add_mage(s,9)
    cmd = ('act','blast','worker','cast',blast,'--dice','19','10')
    receipt = dm(s,*cmd)
    assert receipt == dm(s,*cmd) and receipt['wrath'] == dict(type='bludgeoning',raw=2,damage=2)
    play(s,'enemy','enemy-turn')
    # Exercise the guard on a restored turn with a previous hit already recorded.
    with sqlite3.connect(s) as db:
        db.execute('UPDATE encounter SET wrath_used=1')
    assert not dm(s,'resume')['wrathReady']
    play(s,'twice','cast',blast,fail=True)
    play(s,'twice-arrow','shoot','wrath mage',fail=True)
    assert used(s)
    print('Removal, DM replay and persisted spent-turn guard passed')

    s = start('migrate','dao-v6')
    add_mage(s,9)
    play(s,'curse','cast','hex dex mage')
    with sqlite3.connect(s) as db:
        db.executescript('ALTER TABLE encounter DROP COLUMN wrath_used; PRAGMA user_version=64;')
    play(s,'advance','end-turn')
    assert not used(s) and look(s)['concentration'] == 'Hex'
    assert 'wrath_ready' not in look(s)
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone() == (82,)
    print('Live v64 encounter migration passed')

    s = start('melee')
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    run('npc-defense',s,'watch','bludgeoning','resistance')
    spell_result(s,'fight','fight','watch',19,1)
    d = spell_result(s,'staff','attack','wrath watch',19,6)['details']
    assert d['weapon_attack']['damage'] == 3, d['weapon_attack']
    assert d['wrath']['damage'] == 1
    print('Shared bludgeoning pool passed')

    # The target makes a single DC 11 concentration check for the combined 22.
    from clouds import position
    s = start('concentration')
    run('npc-add',s,'mage','Wizard','Willowbank','archmage','99','1','0')
    spell_result(s,'fight','fight','mage',1,19)
    position(s,'mage',9,4)
    spell_result(s,'fog','enemy-cast','fog-cloud 15,9')
    play(s,'mark','cast','hex dex mage')
    hit = spell_result(s,'stack','cast','eldritch-blast wrath mage',19,10,6,9)
    assert 'concentration breaks (10 vs DC 11)' in hit['message'],hit['message']
    assert not look(s)['cloud_cells']
    print('Combined strike produced one concentration check at DC 11')
