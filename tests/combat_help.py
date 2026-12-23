"""Combat Help through independent CLI processes, with deterministic attack rolls."""
import json
from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from healing import spell_result
from smoke import run, BUNDLE
from spell_slots import look
from willowbank import play


def setup(name, imp=False, initiative=(15, 1, 20), extra=None):
    save = root / (name + '.sqlite')
    run('init', save, BUNDLE)
    run('actor-add', save, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(save, 'start', 'start', 'dao-v9' if imp else 'dao-v1')
    run('npc-add', save, 'watch', 'Watch', 'Willowbank', 'guard')
    if imp:
        play(save, 'summon', 'ritual', 'find-familiar')
        helper = 'chain-spirit'
    else:
        helper = 'ally'
        run('npc-add', save, helper, 'Scout', 'Willowbank', 'guard')
        run('npc-side', save, helper, 'party')
    if extra:
        run('npc-add', save, 'other', 'Other', 'Willowbank', 'guard')
        run('npc-side', save, 'other', extra)
        helper += ',other'
    spell_result(save, 'fight', 'fight', 'watch,' + helper, *initiative)
    return save


def pending(save):
    return [a['help'] for a in look(save)['actors'] if 'help' in a]


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    target = 'player:worker npc:watch'
    s = setup('imp', True)
    for bad in ('', 'player:worker', 'watch ally', 'chain-spirit watch', 'player:worker chain-spirit', target+' extra'):
        play(s, 'bad', 'npc-help', bad, fail=True)
    position(s, 'chain-spirit', 7, 4)
    play(s, 'far', 'npc-help', target, fail=True)
    play(s, 'walk', 'familiar-step', '5,4')
    cmd = ('dm', s, 'act', 'assist', 'worker', 'npc-help', target)
    receipt = json.loads(run(*cmd))
    assert receipt == json.loads(run(*cmd))
    assert any(a.get('helpForYou') for a in receipt['visible'])
    assert json.loads(run('dm',s,'resume'))['helpForYou']==[[4,4]]
    assert pending(s)==[dict(allySeat=0,targetSeat=1)]
    play(s, 'again', 'npc-help', target, fail=True)
    play(s, 'abort', 'attack', 'watch', '--dice', '2', fail=True)
    assert pending(s)
    miss = spell_result(s,'miss','attack','watch',2,3)
    assert miss['details']['helpUsed'] and not pending(s)
    assert 'helpForYou' not in json.loads(run('dm',s,'resume'))

    s = setup('cancel')
    assert spell_result(s,'assist','npc-help',target)['details']['helpGiven']
    # Adjacent hostile imposes disadvantage on a ranged spell.
    hit = spell_result(s,'blast','cast','eldritch-blast watch',18,3)
    assert hit['details']['helpUsed'] and not pending(s)

    s = setup('range')
    position(s,'watch',6,4)
    spell_result(s,'assist','npc-help',target)
    hit = spell_result(s,'blast','cast','eldritch-blast watch',1,18,3)
    assert hit['details']['helpUsed'] and not pending(s)

    s = setup('expiry')
    play(s,'assist','npc-help',target)
    play(s,'pass','end-turn')
    assert pending(s)
    spell_result(s,'miss','npc-melee','player:worker',1)
    assert not pending(s)

    # Two distractions confer just one advantage and both are consumed.
    s = setup('double', True, (12,1,20,17), 'party')
    play(s,'first','npc-help',target)
    play(s,'second','npc-help',target)
    assert len(pending(s))==2
    miss = spell_result(s,'miss','attack','watch',1,3)
    assert miss['details']['helpUsed'] and not pending(s)

    # A different attacker can't take the designated ally's advantage.
    s = setup('different-ally', True, (12,1,20,17), 'party')
    play(s,'assist','npc-help',target)
    miss = spell_result(s,'miss','npc-melee','watch',2)
    assert 'helpUsed' not in miss['details'] and pending(s)
    spell_result(s,'player','attack','watch',2,3)
    assert not pending(s)

    s = setup('other-target', True, (15,1,20,3), 'hostile')
    position(s,'other',3,5)
    play(s,'assist','npc-help',target)
    miss = spell_result(s,'other','attack','other',2)
    assert 'helpUsed' not in miss['details'] and pending(s)

    s = setup('defeat', True, (10,15,20))
    play(s,'assist','npc-help',target)
    spell_result(s,'defeat','npc-melee','npc:chain-spirit',20,6,6)
    assert not pending(s)
    spell_result(s,'normal','attack','watch',2)

    # Hostile Help also applies to a reaction before the beneficiary's turn.
    s = setup('reaction', False, (15,20,1,3), 'hostile')
    position(s,'other',3,5)
    play(s,'assist','npc-help','npc:other player:worker')
    assert 'helpForYou' not in json.loads(run('dm',s,'resume'))
    reaction = spell_result(s,'leave','step','1,4',1,2,3)
    assert reaction['details']['helpUsed'] and not pending(s)

    s = setup('reverse',initiative=(20,1,14))
    with sqlite3.connect(s) as db:
        db.executescript('ALTER TABLE encounter_fighter DROP COLUMN help_ally;'
                         'ALTER TABLE encounter_fighter DROP COLUMN help_target; PRAGMA user_version=67;')
    assert not pending(s)
    play(s,'assist','help','npc:ally npc:watch')
    assert pending(s)==[dict(allySeat=2,targetSeat=1)]
    hit = spell_result(s,'ally-hit','npc-melee','npc:watch',1,18,4)
    assert hit['details']['helpUsed'] and not pending(s)
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(81,)
    print('Help geometry, replay, expiry, cancellation, melee and spell rolls, migration passed')
