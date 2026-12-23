"""Nonphysical placement, private discovery, witnesses and recast lifecycle."""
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
from scorching_ray import setup_targets
from terrain import place


def start(name, profile='dao-v6'):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(s, 'start', 'start', profile)
    return s


def dm(s,*args):
    return json.loads(run('dm',s,*args))


def knows(s, name):
    return actor_view(s,name)['knows_illusion']


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    image = 'minor-illusion image 6,4 a wooden toll chest'
    sound = 'minor-illusion sound 6,4 a clerk\'s voice saying "halt"'
    s = start('prior','dao-v5')
    play(s,'deny','cast',image,fail=True)
    s = start('local')
    for i, text in enumerate(['minor-illusion', 'minor-illusion smell 4,4 roses',
                              'minor-illusion image 4,4', 'minor-illusion image 10,4 chest',
                              'minor-illusion sound 0,4 boom', 'minor-illusion sound 4,4 ' + 'a'*121]):
        play(s,f'bad{i}','cast',text,fail=True)
    cmd = ('act','decoy','worker','cast',sound)
    receipt = dm(s,*cmd)
    assert receipt == dm(s,*cmd)
    effect = dm(s,'resume')['illusion']
    assert receipt['illusion'] == effect
    assert effect == dict(kind='sound',x=6,y=4,seconds=60,description=sound.split(' ',3)[3])
    assert look(s)['spell_slots'][1] == 2
    play(s,'replace','cast',image)
    assert look(s)['illusion']['kind'] == 'image'
    play(s,'dismiss','dismiss-illusion')
    assert 'illusion' not in dm(s,'resume')
    play(s,'again','cast',sound)
    play(s,'expire','wait','1')
    assert 'illusion' not in look(s)
    print('Local placement, spellbook, DM replay, replacement and expiry passed')

    s = start('observers')
    setup_targets(s,['ash','birch'])
    play(s,'hex','cast','hex int ash')
    play(s,'image','cast',image)
    assert look(s)['concentration'] == 'Hex' and look(s)['illusion']['dc'] == 14
    first = spell_result(s,'try','npc-investigate','',19,13)['details']
    assert first['investigation'] == {'total':13,'dc':14} and not knows(s,'ash')
    second = spell_result(s,'other','npc-investigate','',14)['details']
    assert second['illusionEvent'] == 'discerned' and knows(s,'birch') and not knows(s,'ash')
    assert 'discerned' not in str(dm(s,'resume'))
    play(s,'sound','cast',sound)
    assert not knows(s,'birch') and not knows(s,'ash')
    play(s,'bad-touch','npc-touch-image',fail=True)
    spell_result(s,'check','npc-investigate','',20,20)
    assert knows(s,'ash') and not knows(s,'birch')
    print('Independent discovery, Hex checks and recast reset passed')

    s = start('witness')
    setup_targets(s,['ash','birch','cedar'])
    position(s,'cedar',12,4)
    place(s,11,4,'wall')
    play(s,'chest','cast','minor-illusion image 7,4 a silver chest')
    assert actor_view(s,'ash')['perceives_illusion']
    assert not actor_view(s,'cedar')['perceives_illusion']
    play(s,'reach','npc-touch-image')
    assert knows(s,'ash') and knows(s,'birch') and not knows(s,'cedar')
    play(s,'pass','enemy-turn')
    play(s,'blocked','npc-investigate',fail=True)
    print('Visible physical interaction and blocked witnesses passed')

    s = start('cross')
    setup_targets(s,['ash','birch'])
    play(s,'box','cast','minor-illusion image 5,4 a barrel')
    play(s,'pass1','enemy-turn')
    play(s,'pass2','enemy-turn')
    play(s,'walk','step','5,4')
    assert actor_view(s,'worker')['x'] == 5 and knows(s,'ash') and knows(s,'birch')
    play(s,'dismiss','dismiss-illusion')
    assert 'illusion' not in look(s)
    s = start('forced')
    setup_targets(s,['ash'])
    play(s,'box','cast','minor-illusion image 9,4 a barrel')
    play(s,'pass','enemy-turn')
    spell_result(s,'blast','cast','eldritch-blast push10 ash',19,5)
    assert actor_view(s,'ash')['x'] == 10 and knows(s,'ash')
    print('Walking and Repelling Blast cross images without collision')

    s = start('counter')
    play(s,'first','cast',image)
    run('npc-add',s,'mage','Wizard','Willowbank','archmage','99','0','1')
    spell_result(s,'fight','fight','mage',19,1)
    d = spell_result(s,'countered','cast',sound)['details']
    assert d['countered'] and look(s)['illusion']['kind'] == 'image'
    s = start('fog')
    run('npc-add',s,'ash','Wizard','Willowbank','archmage','99','1','0')
    spell_result(s,'fight','fight','ash',19,1)
    play(s,'chest','cast',image)
    spell_result(s,'fog','enemy-cast','fog-cloud 6,4')
    assert not actor_view(s,'ash')['perceives_illusion']
    play(s,'voice','cast',sound)
    assert actor_view(s,'ash')['perceives_illusion']
    print('Counterspell rollback and separate sight and hearing passed')

    s = start('secret')
    setup_targets(s,['ash','birch'])
    play(s,'cast','cast',image)
    play(s,'fail','npc-investigate','--dice','20','1',fail=True)
    assert not knows(s,'ash') and actor_view(s,'ash')['current']
    cmd = ('act','inspect','worker','npc-investigate','--dice','20')
    result = dm(s,*cmd)
    assert result == dm(s,*cmd) and knows(s,'ash') and not knows(s,'birch')
    for key in ('investigation','discerned','knows_illusion','illusionEvent'):
        assert key not in str(result) and key not in str(dm(s,'resume'))
    play(s,'pass','enemy-turn')
    play(s,'replace','cast',image)
    assert not knows(s,'ash')
    print('Private discovery stays out of DM receipts across replay and rollback')

    s = start('upgrade','dao-v5')
    play(s,'vanish','cast','invisibility')
    with sqlite3.connect(s) as db:
        db.executescript('DROP TABLE illusion_discovery; DROP TABLE minor_illusion; PRAGMA user_version=63;')
    play(s,'time','wait','1')
    assert look(s)['invisible_seconds'] == 3540 and 'illusion' not in look(s)
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone() == (81,)
    s = start('interaction')
    play(s,'vanish','cast','invisibility')
    play(s,'appear','cast',image)
    assert not look(s)['concentration'] and look(s)['spell_slots'][1] == 1
    print('Schema upgrade and noncombat Invisibility reveal passed')
