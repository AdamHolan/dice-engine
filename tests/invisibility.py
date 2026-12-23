"""Observer-relative sight. Invisible characters retain a known position."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from spell_slots import look
from conditions import actor_view
from clouds import position


def start(name, profile='dao-v5'):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(s, 'start', 'start', profile)
    return s


def fight(s, wizard=False, counter=0):
    if wizard:
        run('npc-add', s, 'foe', 'Mage', 'Willowbank', 'archmage', '99', '2', str(counter))
    else:
        run('npc-add', s, 'foe', 'Guard', 'Willowbank', 'guard')
    spell_result(s, 'fight', 'fight', 'foe', 19, 1)


def dm(s,*args):
    return json.loads(run('dm', s, *args))


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = start('old','dao-v4')
    play(s,'deny','cast','invisibility',fail=True)
    s = start('walk')
    cmd = ('act','vanish','worker','cast','invisibility self')
    receipt = dm(s,*cmd)
    assert receipt == dm(s,*cmd) and receipt['invisibleSeconds'] == 3600
    assert dm(s,'resume')['invisibleSeconds'] == 3600
    assert look(s)['spell_slots'][1] == 1
    fight(s)
    assert actor_view(s,'foe')['visible_to_player']
    play(s,'move','step','1,4')
    assert actor_view(s,'foe')['reaction_available']
    assert actor_view(s,'worker')['x'] == 1
    assert dm(s,'look','self')['invisibleSeconds'] > 0
    play(s,'invalid','cast','misty-step 0,4',fail=True)
    assert look(s)['concentration'] == 'Invisibility'
    receipt = dm(s,'act','jump','worker','cast','misty-step 7,4')
    assert receipt['invisibleSeconds'] == 0 and not look(s)['concentration']
    print('Invisible movement, failed cast rollback and DM replay passed')

    s = start('sight')
    fight(s,True)
    spell_result(s,'veil','cast','invisibility')
    play(s,'missiles','enemy-cast','magic-missile',fail=True)
    assert 'visible target' in play(s,'hold','enemy-cast','hold-person',fail=True)
    spell_result(s,'blind','enemy-melee','',19,1)
    assert look(s)['hp'] == 24 and look(s)['concentration'] == 'Invisibility'
    result = spell_result(s,'blast','cast','eldritch-blast foe',1,19,6)
    hit, = result['details']['spell_attacks']['attacks']
    assert hit['damage'] == 10 and not look(s)['concentration']
    spell_result(s,'missiles','enemy-cast','magic-missile',1,1,1)
    assert look(s)['hp'] == 18
    print('Sight requirements and asymmetric attack rolls passed')
    s = start('counter')
    fight(s,True,1)
    d = spell_result(s,'seen','cast','invisibility')['details']
    assert d['countered'] and not look(s)['concentration'] and look(s)['spell_slots'][1] == 1
    s = start('unseen')
    play(s,'veil','cast','invisibility')
    fight(s,True,1)
    d = spell_result(s,'strike','cast','eldritch-blast foe',1,2)['details']
    assert not d.get('countered') and d['invisibleSeconds'] == 0
    assert 'Third-level slots 1' in run('npc',s,'foe')
    assert not look(s)['concentration']
    s = start('replacement')
    play(s,'veil','cast','invisibility')
    fight(s,True,1)
    spell_result(s,'hex','cast','hex dex foe')
    assert look(s)['concentration'] == 'Hex'
    assert 'Third-level slots 1' in run('npc',s,'foe')
    play(s,'blocked','cast','invisibility',fail=True)
    assert look(s)['concentration'] == 'Hex'
    print('Counterspell sight, failed opening attack and concentration replacement passed')

    for save in [1,20]:
        s = start(f'area-{save}')
        play(s,'veil','cast','invisibility')
        fight(s,True,1)
        position(s,'foe',12,4)
        play(s,'done','end-turn')
        d = spell_result(s,'blast','enemy-cast','fireball 3,4',*([1]*8),1,save)['details']
        assert look(s)['hp'] == 16
        assert bool(d['invisibleSeconds']) == (save == 20)
        assert bool(look(s)['concentration']) == (save == 20)
    s = start('weapon')
    play(s,'veil','cast','invisibility')
    fight(s)
    d = spell_result(s,'miss','attack','foe',1,2)['details']
    assert d['invisibleSeconds'] == 0
    s = start('shove')
    play(s,'veil','cast','invisibility')
    fight(s)
    d = spell_result(s,'push','shove','foe',1,20)['details']
    assert d['invisibleSeconds'] == 0
    print('Area saves, weapon misses and shove reveal passed')

    s = start('clock')
    play(s,'veil','cast','invisibility')
    for i in range(6):
        play(s,f'wait{i}','wait','10')
    assert 'invisibleSeconds' not in dm(s,'resume') and not look(s)['concentration']
    s = start('upgrade','dao-v4')
    play(s,'prep','cast','armor-of-agathys')
    with sqlite3.connect(s) as db:
        db.executescript("""
            ALTER TABLE play_state DROP COLUMN concentration_kind;
            ALTER TABLE play_state ADD COLUMN concentration_kind INTEGER NOT NULL DEFAULT 0
                CHECK(concentration_kind BETWEEN 0 AND 16 OR concentration_kind IN (18,20,21)
                    OR concentration_kind BETWEEN 23 AND 28 OR concentration_kind IN (30,31));
            PRAGMA user_version=62;
        """)
    play(s,'upgrade','wait','1')
    assert look(s)['temporary_hp'] == 10
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone() == (81,)
        db.execute('UPDATE play_state SET concentration_kind=32')
        db.rollback()
    print('Invisibility expiry and retained old profile passed')

    s = start('auto')
    fight(s,True)
    play(s,'veil','cast','invisibility')
    result = spell_result(s,'blind','enemy-turn','',19,1)
    assert 'misses' in result['message'] and look(s)['hp'] == 24
    assert 'First-level slots 2' in run('npc',s,'foe')
    play(s,'reveal','end-concentration')
    play(s,'done','end-turn')
    spell_result(s,'seen','enemy-turn','',1,1,1)
    assert 'First-level slots 1' in run('npc',s,'foe') and look(s)['hp'] == 18
    s = start('action')
    fight(s)
    play(s,'safe','disengage')
    play(s,'invalid','cast','invisibility',fail=True)
    assert look(s)['spell_slots'][1] == 2
    s = start('fog')
    fight(s,True)
    play(s,'veil','cast','invisibility')
    spell_result(s,'fog','enemy-cast','fog-cloud 3,4')
    assert not actor_view(s,'foe')['visible_to_player']
    spell_result(s,'blind','attack','foe',1)
    assert not look(s)['concentration']
    print('Autonomous enemy fallback, action limits and mutual obscurity passed')
