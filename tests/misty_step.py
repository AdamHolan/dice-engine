"""Teleport arrival, action economy and independent grant persistence."""
import json
from pathlib import Path
import tempfile
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from spell_slots import look
from hazards import add_mage
from conditions import actor_view
from terrain import place


def start(name, profile='dao-v3'):
    save = root / (name + '.sqlite')
    run('init', save, BUNDLE)
    run('actor-add', save, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(save, 'start', 'start', profile)
    return save


def player():
    return actor_view(s, 'worker')


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = start('previous', 'dao-v2')
    add_mage(s, 9)
    play(s, 'denied', 'cast', 'misty-step 6,4', fail=True)
    s = start('range')
    add_mage(s, 12)
    place(s, 3, 5, 'wall')
    for i, dest in enumerate(['3,4', '0,4', '10,4', '3,5', '3,6', 'bad']):
        play(s, f'bad{i}', 'cast', 'misty-step ' + dest, fail=True)
    assert look(s)['free_casts'] == {'hex': 1, 'misty-step': 1}
    def jump():
        return spell_result(s, 'jump', 'cast', 'misty-step 9,4')['details']
    d = jump()
    assert d['grant_payment'] == 'grant' and jump() == d
    assert player()['x'] == 9 and player()['movement_feet'] == 30
    assert look(s)['free_casts'] == {'hex': 1, 'misty-step': 0}
    play(s, 'bonus', 'cast', 'hex dex mage', fail=True)
    play(s, 'spell', 'cast', 'spike-growth 11,4', fail=True)
    spell_result(s, 'blast', 'cast', 'eldritch-blast mage', 19, 8)
    spell_result(s, 'enemy', 'enemy-turn', '')
    spell_result(s, 'curse', 'cast', 'hex dex mage')
    play(s, 'end', 'end-turn')
    spell_result(s, 'enemy2', 'enemy-turn', '')
    d = spell_result(s, 'back', 'cast', 'misty-step 3,4')['details']
    assert d['grant_payment'] == 'slot' and look(s)['spell_slots'][1] == 1
    assert look(s)['concentration'] == 'Hex'
    assert look(s)['free_casts'] == {'hex': 0, 'misty-step': 0}
    play(s, 'leave', 'withdraw', 'Willowbank Granary')
    play(s, 'short', 'short-rest')
    assert look(s)['free_casts'] == {'hex': 0, 'misty-step': 0}
    assert look(s)['spell_slots'][1] == 2
    play(s, 'long', 'long-rest')
    assert look(s)['free_casts'] == {'hex': 1, 'misty-step': 1}
    s = start('reaction')
    run('npc-add', s, 'watch', 'Guard', 'Willowbank', 'guard')
    spell_result(s, 'fight', 'fight', 'watch', 20, 1)
    assert actor_view(s, 'watch')['x'] == 4
    play(s, 'occupied', 'cast', 'misty-step 4,4', fail=True)
    spell_result(s, 'jump', 'cast', 'misty-step@2 8,4')
    assert look(s)['free_casts']['misty-step'] == 1 and look(s)['spell_slots'][1] == 1
    assert actor_view(s, 'watch')['reaction_available'] and player()['x'] == 8
    s = start('entry')
    run('npc-add', s, 'mage', 'Wizard', 'Willowbank', 'archmage', '99', '2', '0')
    spell_result(s, 'fight', 'fight', 'mage', 1, 19)
    spell_result(s, 'grease', 'enemy-cast', 'grease 7,4')
    play(s, 'rollback', 'cast', 'misty-step 7,4', '--dice', '1', '2', fail=True)
    assert player()['x'] == 3 and look(s)['free_casts']['misty-step'] == 1
    d = spell_result(s, 'land', 'cast', 'misty-step 7,4', 1)['details']
    event, = d['hazard_events']
    assert event['trigger'] == 'entry' and event['fell'] and player()['prone']
    s = start('thorns')
    add_mage(s, 12)
    spell_result(s, 'grow', 'cast', 'spike-growth 8,4')
    spell_result(s, 'enemy', 'enemy-turn', '')
    spell_result(s, 'jump', 'cast', 'misty-step 8,4')
    assert player()['x'] == 8 and look(s)['hp'] == 24
    s = start('counter')
    run('npc-add', s, 'mage', 'Wizard', 'Willowbank', 'archmage', '99', '0', '1')
    spell_result(s, 'fight', 'fight', 'mage', 19, 1)
    d = spell_result(s, 'counter', 'cast', 'misty-step 6,4')['details']
    assert d['countered'] and 'teleport' not in d and player()['x'] == 3
    assert look(s)['free_casts']['misty-step'] == 0
    play(s, 'again', 'cast', 'misty-step 6,4', fail=True)
    s = start('fog')
    run('npc-add', s, 'mage', 'Wizard', 'Willowbank', 'archmage', '99', '2', '0')
    spell_result(s, 'fight', 'fight', 'mage', 1, 19)
    spell_result(s, 'fog', 'enemy-cast', 'fog-cloud 8,4')
    play(s, 'blind', 'cast', 'misty-step 7,4', fail=True)
    assert look(s)['free_casts']['misty-step'] == 1
    s = start('web')
    run('npc-add', s, 'mage', 'Wizard', 'Willowbank', 'archmage', '99', '0', '0')
    spell_result(s, 'fight', 'fight', 'mage', 1, 19)
    spell_result(s, 'web', 'enemy-cast', 'web 3,4', 1)
    assert player()['restrained']
    spell_result(s, 'escape', 'cast', 'misty-step 9,4')
    assert not player()['restrained'] and player()['x'] == 9
    s = start('dm')
    add_mage(s, 12)
    play(s, 'action', 'disengage')
    def jump_chat():
        return json.loads(run('dm', s, 'act', 'jump', 'worker', 'cast', 'misty-step 7,4'))
    receipt = jump_chat()
    assert receipt == jump_chat() and receipt['grantPayment'] == 'grant'
    assert receipt['teleport'] == {'from': [3, 4], 'to': [7, 4]}
    assert player()['action_spent']
    view = json.loads(run('dm', s, 'resume'))
    assert view['freeCasts'] == {'hex': 1, 'misty-step': 0}
    print('Misty Step grants, landing, reactions, hazard timing and DM replay passed')
