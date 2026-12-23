"""Guessed weapon squares, fog, private misses and moving invisible targets."""
import json
import tempfile
from pathlib import Path
from smoke import BUNDLE, run
from willowbank import play
from conditions import actor_view
from healing import spell_result
from spell_slots import start_caster
from clouds import position
from terrain import place


def fog(name, x):
    save = root / (name+'.sqlite')
    start_caster(save, 5)
    run('npc-add',save,'mage','Wizard','Willowbank','archmage','99','1','0')
    spell_result(save,'fight','fight','mage',1,19)
    position(save,'mage',x,4)
    spell_result(save,'fog','enemy-cast','fog-cloud 5,4')
    spell_result(save,'quiet','hide','',18)
    spell_result(save,'hidden','npc-hide','',18)
    assert actor_view(save,'mage')['hiddenFromSeats']==1
    assert actor_view(save,'worker')['hiddenFromSeats']==2
    return save


def guess(s, *rolls):
    play(s,'by-id','shoot','mage',fail=True)
    cmd = ('dm',s,'act','guess','worker','shoot','6,4|Arrows','--dice',*map(str,rolls))
    result = json.loads(run(*cmd))
    assert result==json.loads(run(*cmd))
    assert result['guess']=={'at':[6,4],'hit':False,'ammoSpent':True},result
    assert 'attack' not in result and 'mage' not in str(result)
    assert '19 x Arrows' in run('inventory',s)
    assert 'hiddenFromSeats' not in actor_view(s,'worker')
    assert actor_view(s,'mage')['hiddenFromSeats']==1
    play(s,'twice','shoot','6,4',fail=True)
    return result


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    # Fog blinds both sides, cancelling the edge against an actual defender.
    occupied = guess(fog('miss',6),1)
    empty = guess(fog('empty',7),20,20)
    assert occupied == empty,(occupied,empty)

    s = fog('hit',6)
    play(s,'far','attack','6,4',fail=True)
    play(s,'bad','shoot','0,4',fail=True)
    play(s,'self','shoot','3,4',fail=True)
    place(s,5,4,'wall')
    play(s,'wall','shoot','6,4',fail=True)
    place(s,5,4,'clear')
    play(s,'rollback','shoot','7,4','--dice','1','1','1',fail=True)
    assert '20 x Arrows' in run('inventory',s)
    hit = spell_result(s,'hit','shoot','6,4',18,3,20)
    assert hit['details']['guess']['hit']
    assert hit['details']['weapon_attack']['damage']==5
    assert '19 x Arrows' in run('inventory',s)
    print('Fog guesses, identical misses, replay, geometry, rollback and shortbow hits passed')

    s = fog('staff',4)
    hit = spell_result(s,'hit','attack','4,4',18,3,20)
    assert hit['details']['guess']=={'at':[4,4],'hit':True,'ammoSpent':False}
    assert '20 x Arrows' in run('inventory',s)

    s = root/'invisible.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','stealth')
    play(s,'start','start','dao-v10')
    run('npc-add',s,'watch','Watch','Willowbank','guard')
    spell_result(s,'fight','fight','watch',20,1)
    play(s,'veil','cast','invisibility')
    spell_result(s,'blind','npc-melee','player:worker',19,1)
    spell_result(s,'hide','hide','',18)
    play(s,'wait','npc-turn')
    play(s,'move','step','3,5')
    play(s,'end','end-turn')
    play(s,'id','npc-melee','player:worker',fail=True)
    stale = spell_result(s,'stale','npc-melee','3,4',20,20)
    assert not stale['details']['guess']['hit']
    assert actor_view(s,'worker')['hiddenFromSeats']==2
    play(s,'pass','end-turn')
    hit = spell_result(s,'correct','npc-melee','3,5',19,18,2,20)
    assert hit['details']['guess']['hit']
    print('Melee guesses and an invisible opponent moving after Hide passed')

    # Attacking empty air still costs the invisible attacker their concealment.
    play(s,'hide-again','hide','--dice','18')
    play(s,'wait-again','npc-turn')
    miss = spell_result(s,'swing','attack','2,5',20,20)
    assert miss['details']['invisibleSeconds']==0
    assert 'hiddenFromSeats' not in actor_view(s,'worker')

    s = fog('cover',7)
    place(s,5,4,'cover')
    shot = spell_result(s,'covered','shoot','7,4',19,2,20)
    assert shot['details']['weapon_attack']['cover'] > 0
    print('Empty melee reveals an invisible attacker and a guessed shot uses cover')
