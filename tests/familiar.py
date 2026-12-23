"""Persistent familiar lifecycle across independent engine invocations."""
import json
from pathlib import Path
import sqlite3
import tempfile
import subprocess
from smoke import run, BUNDLE, BIN
from healing import spell_result
from willowbank import play
from spell_slots import look


def start(name, profile='dao-v9'):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(s,'start','start',profile)
    return s


def dm(s,*args):
    return json.loads(run('dm',s,*args))


def query(s,sql):
    with sqlite3.connect(s) as db:
        return db.execute(sql).fetchall()

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = start('old','dao-v8')
    with sqlite3.connect(s) as db:
        db.executescript('DROP TABLE familiar_bond; PRAGMA user_version=66;')
    assert 'familiar' not in look(s)
    play(s,'old','ritual','find-familiar',fail=True)
    assert query(s,'PRAGMA user_version') == [(81,)]
    s = start('bond')
    before = look(s)
    assert before['familiar']=='unbound'
    play(s,'abort','ritual','find-familiar','--dice','1',fail=True)
    assert look(s)==before
    cmd = ('act','summon','worker','ritual','find-familiar')
    receipt = dm(s,*cmd)
    assert receipt == dm(s,*cmd)
    assert dm(s,'resume')['familiar']==dm(s,'look','self')['familiar']=='chain-spirit following 10/10'
    assert look(s)['seconds']==before['seconds']+4200 and look(s)['spell_slots']==before['spell_slots']
    assert query(s,"SELECT quantity FROM inventory WHERE name='Familiar incense'")==[(1,)]
    play(s,'repeat','cast','find-familiar',fail=True)
    run('npc-side',s,'chain-spirit','hostile',fail=True)
    facts = [dict(kind='knowledge', key='token', value='cobalt', audience=['npc:chain-spirit'])]
    subprocess.run([BIN,'dm',s,'remember','memory','-'],input=json.dumps(dict(facts=facts)),text=True,check=True,capture_output=True)
    play(s,'stay','order-familiar','stay')
    play(s,'go','move','Willowbank Granary')
    assert look(s)['familiar']=='away'
    play(s,'dismiss','dismiss-familiar')
    assert look(s)['familiar']=='dismissed'
    play(s,'recall','recall-familiar')
    play(s,'follow','order-familiar','follow')
    play(s,'back','move','Willowbank')
    assert look(s)['familiar']=='chain-spirit following 10/10'
    play(s,'enter','enter-vessel')
    assert look(s)['familiar']=='away'
    play(s,'inside','dismiss-familiar',fail=True)
    play(s,'exit','exit-vessel')
    run('npc-add',s,'watch','Watch','Willowbank','guard')
    spell_result(s,'fight','fight','watch,chain-spirit',10,15,20)
    assert dm(s,'resume')['next']=='familiar turn'
    play(s,'far','familiar-step','12,3',fail=True)
    play(s,'illegal','npc-melee','npc:watch',fail=True)
    play(s,'step','familiar-step','5,4')
    play(s,'done','npc-turn')
    hit = spell_result(s,'hit','enemy-melee','npc:chain-spirit',20,6,6)
    assert hit['details']['familiarEvent']=='defeated'
    assert look(s)['familiar']=='defeated'
    play(s,'leave','withdraw','Willowbank Granary')
    play(s,'free','recall-familiar',fail=True)
    now = look(s)['seconds']
    play(s,'restore','cast','find-familiar')
    assert look(s)['seconds']==now+3600 and look(s)['spell_slots'][1]==1
    assert look(s)['familiar']=='chain-spirit following 10/10'
    assert query(s,'SELECT owner, spirit FROM familiar_bond')==[('worker','chain-spirit')]
    assert dm(s,'facts','npc:chain-spirit')[0]['value']=='cobalt'
    assert not dm(s,'facts','player') and 'cobalt' not in str(dm(s,'resume'))
    assert not query(s,'PRAGMA foreign_key_check')

    s = start('wound')
    play(s,'bond','ritual','find-familiar')
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    spell_result(s,'fight','fight','watch,chain-spirit',15,20,1)
    spell_result(s,'hit','enemy-melee','npc:chain-spirit',17,3)
    play(s,'leave','withdraw','Willowbank Granary')
    wounded = look(s)['familiar']
    assert wounded=='chain-spirit following 6/10', wounded
    play(s,'dismiss','dismiss-familiar')
    play(s,'recall','recall-familiar')
    assert look(s)['familiar']==wounded

    for item in ['Familiar incense','Brass brazier']:
        s = start(item)
        with sqlite3.connect(s) as db:
            db.execute('DELETE FROM inventory WHERE name=?',(item,))
        before = look(s)
        play(s,'fail','cast','find-familiar',fail=True)
        assert before==look(s)

    s = start('clock')
    run('npc-add',s,'courier','Courier','Willowbank','guard')
    play(s,'veil','cast','invisibility')
    run('npc-schedule',s,'courier','South Road','0')
    assert look(s)['concentration']=='Invisibility'
    play(s,'ritual','ritual','find-familiar')
    assert not look(s)['concentration'] and look(s)['spell_slots'][1]==1
    assert 'South Road' in run('npc',s,'courier') and 'on the road' not in run('npc',s,'courier')
    run('npc-schedule',s,'chain-spirit','South Road','0',fail=True)
    run('play',s,'wrong','intruder','dismiss-familiar',fail=True)
    assert look(s)['familiar']=='chain-spirit following 10/10'

    s = start('collision')
    run('npc-add',s,'chain-spirit','Other','Willowbank','guard')
    before = look(s)
    play(s,'fail','ritual','find-familiar',fail=True)
    assert before==look(s) and not query(s,'SELECT * FROM familiar_bond')
    assert query(s,"SELECT quantity FROM inventory WHERE name='Familiar incense'")==[(2,)]
print('Familiar lifecycle passed')
