"""M12. Two levels draw from one home through the normal disposable CLI."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sqlite3
import tempfile

from smoke import digest, run

SOURCE = Path(__file__).resolve().parents[1]/'fixtures/residents.odm.workshop'
HOME, UPPER, LOWER = 'Bunkhouse', 'Upper Lock', 'Lower Lock'
SECRET = ('reed-', 'pack-', 'Avel', 'Bessa', 'Caro', 'Del', 'Eno', 'Fia',
          'wardens', 'porters', '"population"', '"selected"', '"rolls"', '"face"', '"dice"')


def dm(*args):
    return json.loads(run('dm',save,*args))


def act(key,action,target=None,*faces,fail=False):
    args=['act',key,'worker',action]
    if target is not None:
        args.append(target)
    if faces:
        args.extend(['--dice',*map(str,faces)])
    if fail:
        before=digest(save)
        run('dm',save,*args,fail=True)
        assert digest(save)==before
        return
    result=dm(*args)
    assert result==dm('receipt',key)==dm(*args)
    return result


def setup(name,src=SOURCE):
    global save
    save=root/(name+'.sqlite')
    run('init',save,src)
    run('actor-add',save,'worker','Guest','1','14','14','14','10','10','12')
    act('start','start','caster')


def private(*args):
    return dm('expedition',*args)


def hidden(receipt):
    checkpoint=dm('checkpoint')
    assert checkpoint==dm('resume')
    visible=json.dumps([receipt,checkpoint,dm('look','surroundings'),dm('facts','player')])
    assert not any(word in visible for word in SECRET),visible


def local():
    rows=private()['local']
    people={n['id']:n['hp'] for n in rows}
    assert len(people)==len(rows)
    return people


def available():
    return {p['id']:p['available'] for p in private()['populations']}


def move(key,to,*faces):
    result=act(key,'move',to,*faces)
    assert result['location']==to
    return result


def selection(key):
    check,=private(key)['checks']
    return check


def invalid():
    for i,patch in enumerate([
        dict(home='Missing'),dict(count=[0,1]),dict(count=[2,0]),dict(count=[1,21]),
        dict(count=[True,2]),dict(count=[2]),dict(id='invalid id'),dict(id='porters'),
        dict(residents=[]),dict(extra=0),dict(residents=['bad']),
    ]):
        doc=json.loads(SOURCE.read_text())
        doc['treedaleExpedition']['populations'][0].update(patch)
        reject(i,doc)
    for i,patch in enumerate([dict(id='reed-a'),dict(id='chain-spirit'),dict(profile='unknown'),
                              dict(roams=1),dict(name=''),dict(extra=True)]):
        doc=json.loads(SOURCE.read_text())
        doc['treedaleExpedition']['populations'][1]['residents'][0].update(patch)
        reject(20+i,doc)
    for i,patch in enumerate([dict(pool=['fixed']),dict(members=[]),dict(populations=[])]):
        doc=json.loads(SOURCE.read_text())
        doc['treedaleExpedition'].update(patch)
        reject(40+i,doc)


def reject(i,doc):
    src=root/'invalid.json'
    src.write_text(json.dumps(doc))
    bad=root/f'invalid-{i}.sqlite'
    run('init',bad,src,fail=True)
    # Failed preparation leaves no partial world or NPC reservations.
    run('init',bad,SOURCE)


def beast_resident():
    doc=json.loads(SOURCE.read_text())
    doc['treedaleExpedition']['populations'][0]['residents'][0]['profile']='giant-rat'
    src=root/'beast.odm.workshop'
    src.write_text(json.dumps(doc))
    setup('beast',src)
    hidden(move('up',UPPER,1,1,1,1))
    assert local()=={'reed-a':7}
    act('fight','fight','reed-a',19,2)
    act('injure','cast','magic-missile reed-a',1,1,1)
    assert act('bite','npc-turn',None,17,1)['hpDelta']==-3
    assert act('retreat','withdraw',HOME)['location']==HOME
    assert available()['wardens']==2
    move('back',UPPER)
    assert local()=={'reed-a':1}


def lifecycle():
    setup('locks')
    assert available()=={'wardens':3,'porters':2}
    run('npc-add',save,'reed-a','Copy',HOME,'guard',fail=True)
    hidden(move('inspect',HOME))
    assert local()=={i:11 for i in ['reed-a','reed-b','reed-c','reed-d','pack-a','pack-b']}
    # A failure on the second rank must also undo the first move.
    for faces in [(1,3),(1,1,2,3),(1,1,2,3,3),(1,1,2,3,1,5)]:
        act('bad','move',UPPER,*faces,fail=True)
    assert len(local())==6 and private()['checked']==[]
    with ThreadPoolExecutor(2) as pool:
        a,b=pool.map(lambda _: move('up',UPPER,1,1,2,3,1),range(2))
    assert a==b
    hidden(a)
    first=selection('up')
    assert first['selected']==['reed-c','reed-a'] and first['requested']==2
    assert local()=={'reed-a':11,'reed-c':11} and available()['wardens']==1
    memory=root/'memory.json'
    memory.write_text(json.dumps(dict(facts=[dict(kind='knowledge',key='lock-duty',
        value='West watch only',audience=['npc:reed-a'])])))
    dm('remember','private-duty',memory)
    # Real spell damage, retreat, death. Ordinary NPC state stays authoritative.
    act('fight','fight','reed-a',19,2)
    act('injure','cast','magic-missile reed-a',1,1,1)
    act('miss','npc-turn',None,1)
    assert act('withdraw','withdraw',HOME)['location']==HOME
    assert local()=={'reed-b':11,'reed-d':11,'pack-a':11,'pack-b':11}
    move('again',UPPER)
    assert local()=={'reed-a':5,'reed-c':11} and not private()['checks']
    act('second','fight','reed-c',19,2)
    act('defeat','cast','magic-missile reed-c',4,4,4)
    assert local()=={'reed-a':5,'reed-c':0}
    # Request three. Only one remains. The non-roamer never leaves home.
    hidden(move('down',LOWER,1,1,3))
    assert selection('down')['selected']==['reed-b'] and selection('down')['requested']==3
    assert local()=={'reed-b':11}
    move('home',HOME)
    assert local()=={'reed-d':11,'pack-a':11,'pack-b':11}
    move('back','Depot')
    act('stock','resupply')
    hidden(move('empty',UPPER,1,1,2))
    assert selection('empty')['selected']==[] and selection('empty')['group'] is None
    assert private()['lastDraw']=='down' and local()=={'reed-a':5,'reed-c':0}
    assert available()=={'wardens':0,'porters':2}
    run('npc-schedule',save,'reed-c',HOME,'0',fail=True)
    run('npc-schedule',save,'reed-a',HOME,'0')
    assert available()['wardens']==0
    act('journey','wait','2')
    assert local()=={'reed-c':0} and available()['wardens']==1
    move('see-home',HOME)
    assert local()['reed-a']==5 and local()['reed-d']==11
    move('redeploy',LOWER,1,1,1)
    assert selection('redeploy')['selected']==['reed-a']
    assert local()=={'reed-a':5,'reed-b':11}
    assert 'West watch only' in str(dm('facts','npc:reed-a'))
    assert not dm('facts','npc:reed-b') and 'West watch only' not in str(dm('resume'))
    assert selection('up')==first and dm('receipt','up')==a
    assert available()['wardens']==0
    with sqlite3.connect(save) as db:
        assert db.execute('SELECT count(*) FROM npc_combatant').fetchone()==(6,)
        assert db.execute('SELECT count(*) FROM expedition_selection').fetchone()==(4,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()


def periodic():
    setup('periodic')
    hidden(move('miss',UPPER,4))
    assert not local()
    act('ten','wait','10')
    act('twenty','wait','10')
    act('almost','wait','9')
    result=act('watch','wait','5',1,2,2,1,2)
    hidden(result)
    assert result['interrupted'] and result['elapsed']==60
    hit=selection('watch')
    assert hit['reason']=='periodic' and hit['rolls']==[2,1] and hit['requested']==3
    assert hit['selected']==['pack-b','pack-a']
    assert local()=={'pack-a':11,'pack-b':11}
    act('more','wait','10')
    act('longer','wait','10')
    act('near','wait','9')
    empty=act('no-interrupt','wait','5',1,2,1,1)
    hidden(empty)
    assert empty['elapsed']==300 and not empty.get('interrupted')
    assert selection('no-interrupt')['selected']==[] and private()['lastDraw']=='watch'


def unavailable():
    setup('orders')
    move('home',HOME)
    run('npc-side',save,'reed-a','party')
    act('join','recruit','reed-a')
    act('stay','stay','reed-a')
    run('npc-schedule',save,'reed-b','Depot','300')
    assert available()['wardens']==1
    move('up',UPPER,1,1,3)
    assert local()=={'reed-c':11}
    move('back',HOME)
    assert 'reed-a' in local() and 'reed-b' in local() and available()['wardens']==0


def simultaneous():
    setup('simultaneous')
    move('up',UPPER,4)
    for i,minutes in enumerate(['10','10','9']):
        act(f'watch-{i}','wait',minutes)
    # One minute of travel triggers a periodic check at the origin, then entry.
    # Rejecting the second draw must undo the first draw and both NPC moves.
    act('tie','move',LOWER,1,1,2,1,1,1,1,fail=True)
    assert available()['wardens']==3 and private()['nextIn']==60
    hidden(move('tie',LOWER,1,1,2,1,1,1,1,3))
    first,last=private('tie')['checks']
    assert first['at']==last['at'] and first['reason']=='periodic' and last['reason']=='entry'
    assert first['selected']==['reed-a','reed-b'] and last['selected']==['reed-c']
    assert local()=={'reed-c':11} and available()['wardens']==0
    move('upper',UPPER)
    assert local()=={'reed-a':11,'reed-b':11}


def home_and_random():
    doc=json.loads(SOURCE.read_text())
    policy=doc['treedaleExpedition']
    policy['areas'][HOME]=True
    policy['populations']=policy['populations'][:1]
    policy['populations'][0]['count']=[1,1]
    src=root/'one.json'
    src.write_text(json.dumps(doc))
    setup('one',src)
    src.unlink()
    # A home encounter finds the actual residents. It cannot place them again.
    hidden(move('home',HOME,1))
    assert selection('home')['selected']==[] and len(local())==4
    assert available()['wardens']==3 and private()['lastDraw'] is None
    move('one',UPPER,1,2)
    assert selection('one')['selected']==['reed-b']
    # Native randomness must also resolve privately, regardless of outcome.
    hidden(move('random',LOWER))
    event=selection('random')
    assert 1<=event['face']<=6
    if event['face']==1:
        assert event['selected'] in (['reed-a'],['reed-c'])
    else:
        assert event['group'] is None and not local()


def upgrade():
    setup('old',SOURCE.with_name('expedition.odm.workshop'))
    move('ridge','Ridge')
    original=move('entry','Gallery',1)
    checks=private('entry')['checks']
    assert local()=={'fen':11,'ves':11}
    with sqlite3.connect(save) as db:
        db.executescript('DROP TABLE expedition_selection; DROP TABLE expedition_resident;'
                         'DROP TABLE expedition_population; PRAGMA user_version=77')
    before=digest(save)
    run('dm',save,'resume',fail=True)
    assert digest(save)==before
    run('look',save)
    assert local()=={'fen':11,'ves':11} and private()['remaining']==1
    assert private('entry')['checks']==checks and move('entry','Gallery',1)==original
    with sqlite3.connect(save) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(81,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    invalid()
    beast_resident()
    lifecycle()
    periodic()
    unavailable()
    simultaneous()
    home_and_random()
    upgrade()
    print('Two-level population, injury, death, return, partial and empty draws, privacy and replay passed.')
