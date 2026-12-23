"""Observer-specific sight, projected forms, combat, and borrowed exploration vision."""
import sqlite3
import json
import tempfile
from pathlib import Path
from smoke import run, BUNDLE
from scenes import MILL
from clouds import position
from willowbank import play
from spell_slots import look
from healing import spell_result

blackout = MILL.with_name('millrace-blackout.json')
imp = 'npc:chain-spirit'
scout = 'npc:scout'


def setup(name, draft, profile='dao-v10'):
    s = root / (name+'.sqlite')
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','18','14','14','8','12','18','deception')
    play(s,'start','start',profile)
    play(s,'summon','ritual','find-familiar')
    play(s,'elf','species','half-elf')
    invalid = json.loads(draft.read_text())
    invalid['layout']['magical_darkness'] = 1
    bad = root/'invalid.json'
    bad.write_text(json.dumps(invalid))
    run('scene-prepare',s,bad,fail=True)
    run('scene-prepare',s,draft)
    assert json.loads(run('scene-draft',s,'South Road'))==json.loads(draft.read_text())
    play(s,'road','move','South Road')
    run('npc-add',s,'watch','Watch','South Road','guard')
    run('npc-add',s,'scout','Scout','South Road','guard')
    run('npc-side',s,'scout','party')
    play(s,'clear','shift-prop','timber 9,5','--dice','18')
    play(s,'send','scout',imp+' side-channel')
    play(s,'other','scout',scout+' side-channel')
    play(s,'join','approach','side-channel')
    return s


def dm(*args):
    return json.loads(run('dm',save,*args))


def gauge(who):
    return any(p['ref']=='prop:gauge' for p in dm('survey',who)['visible'])


def eyes():
    cmd = ('act','eyes','worker','share-senses')
    result = dm(*cmd)
    assert result == dm(*cmd)
    return any(p['name']=='Waterline gauge' for p in result['sharedSight']['visible'])


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    save = setup('normal',MILL)
    assert all(gauge(who) for who in ('player',imp,scout))
    play(save,'dark','douse-prop','lamp')
    assert not look(save)['scene']['lit']
    assert gauge('player') and gauge(imp) and not gauge(scout)
    play(save,'read','examine-prop','gauge')
    play(save,'remove','species','none')
    assert not gauge('player') and eyes()
    assert 'no object' in play(save,'unseen','examine-prop','gauge')
    save = setup('legacy',MILL,'dao-v9')
    play(save,'dark','douse-prop','lamp')
    assert gauge('player') and not gauge(imp) and not eyes()

    save = setup('magic',blackout)
    assert not look(save)['scene']['lit']
    assert not gauge('player') and not gauge(scout) and gauge(imp) and eyes()
    assert 'gauge' not in [p['id'] for p in look(save)['scene']['objects']]
    assert 'no object' in play(save,'read','examine-prop','gauge')
    run('dm',save,'sight','bad',scout,'prop:gauge',fail=True)
    dm('sight','s1',imp,'prop:gauge')
    assert not dm('facts')
    dm('relay','r1',imp,'s1')
    assert 'Waterline gauge' in str(dm('facts'))
    play(save,'hide','cast','invisibility')
    spell_result(save,'fight','fight','watch,chain-spirit,scout',15,1,20,3)
    assert not dm('observe','player')['visible']
    assert not dm('observe',scout)['visible']
    seen = dm('observe',imp)['visible']
    assert seen and dm('observe','player')['from'] not in [a['at'] for a in seen],seen
    position(save,'watch',12,5)
    position(save,'chain-spirit',12,4)
    position(save,'scout',13,4)
    assert [12,5] in [a['at'] for a in dm('observe',imp)['visible']]
    play(save,'help','npc-help','player:worker npc:watch')
    assert 'visible target' in play(save,'hold','cast','hold-person watch',fail=True)
    play(save,'pass','end-turn')
    assert 'visible opponent' in play(save,'no-help','npc-help','player:worker npc:watch',fail=True)
    print('Ordinary darkness, magical darkness, private sight, invisibility, profile isolation and borrowed sight passed')

    # The guard can hide from the warlock and scout, but the imp sees through the blackout.
    play(save,'pass-scout','npc-turn')
    hidden = dm('act','hide-watch','worker','npc-hide','--dice','19')
    assert 'stealthTotal' not in hidden and 'hiddenFromSeats' not in str(hidden)
    watch = next(a for a in look(save)['actors'] if a['id']=='watch')
    assert watch['hiddenFromSeats']==9, watch
    assert [12,5] in [a['at'] for a in dm('observe',imp)['visible']]
    assert 'lastSeen' not in dm('observe','player')
    play(save,'hide-imp','npc-hide','--dice','18')
    spirit = next(a for a in look(save)['actors'] if a['id']=='chain-spirit')
    assert spirit['hiddenFromSeats']==2, spirit
    print('Independent familiar sight and Hide in magical darkness passed')

    # Earlier familiar profile lacks Devil's Sight. Each searcher needs their own success.
    save = setup('search',blackout,'dao-v9')
    spell_result(save,'fight','fight','watch,chain-spirit',12,20,1)
    position(save,'watch',12,5)
    position(save,'chain-spirit',12,4)
    with sqlite3.connect(save) as db:
        db.execute('UPDATE encounter_fighter SET x=13,y=4 WHERE seat=0')
    spell_result(save,'guard-hide','npc-hide','',12)
    play(save,'pass','end-turn')
    result = dm('act','listen','worker','npc-search','--dice','19')
    assert 'searchResult' not in result
    assert dm('observe',imp)['located']==[[12,5]]
    assert 'located' not in dm('observe','player')
    spell_result(save,'wait','npc-search','',10)
    cmd = ('act','my-search','worker','search','--dice','20')
    result = dm(*cmd)
    assert result == dm(*cmd) and result['searchResult']=={'total':21,'located':[[12,5]]},result
    assert not dm('observe','player')['visible']
    print('Private familiar Search and independent player Search passed')

    save = setup('group-search',blackout)
    run('npc-add',save,'second','Second','South Road','guard')
    spell_result(save,'fight','fight','watch,second',1,20,15)
    position(save,'watch',12,5)
    position(save,'second',12,4)
    with sqlite3.connect(save) as db:
        db.execute('UPDATE encounter_fighter SET x=13,y=4 WHERE seat=0')
    spell_result(save,'quiet','npc-hide','',12)
    spell_result(save,'quieter','npc-hide','',18)
    result = dm('act','search','worker','search','--dice','15')
    assert result['searchResult']=={'total':16,'located':[[12,5]]},result
    assert dm('observe','player')['located']==[[12,5]]
    print('One Search check distinguishes two different Stealth rolls')

    save = setup('chain-dark',blackout,'dao-v11')
    spell_result(save,'fight','fight','watch,chain-spirit',12,20,1)
    position(save,'watch',12,5)
    position(save,'chain-spirit',12,4)
    spell_result(save,'guard-hide','npc-hide','',18)
    assert not dm('observe','player')['visible']
    assert dm('observe',imp)['visible']
    result = dm('act','sting','worker','chain-attack','watch','--dice','1','18','1','20','1','1','1')
    assert result['chain']=={'reactionSpent':True} and 'attack' not in result,result
    assert not dm('observe','player')['visible']
    print('Chain strike uses imp sight and keeps unforeseen damage private')
