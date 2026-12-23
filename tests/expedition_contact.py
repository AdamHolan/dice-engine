"""M5. Rehearse contact through separate processes on disposable expedition saves."""
import json
from pathlib import Path
import shutil
import sqlite3
import tempfile

from gear import HILL, grant
from smoke import digest, run

fixture = Path(__file__).resolve().parents[1]/'fixtures'/'expedition.odm.workshop'


def dm(*args):
    return json.loads(run('dm', save, *args))


def act(key, action, target=None, *faces, fail=False):
    args = ['act', key, 'worker', action]
    if target is not None:
        args.append(target)
    if faces:
        args.extend(['--dice', *map(str, faces)])
    if fail:
        before = digest(save)
        run('dm', save, *args, fail=True)
        assert before == digest(save)
        return
    result = dm(*args)
    assert result == dm('receipt', key) == dm(*args)
    return result


def local():
    return {n['id']:n['hp'] for n in dm('expedition')['local']}


def setup():
    run('init',save,fixture)
    run('actor-add',save,'worker','Guest','1','14','14','14','10','10','12')
    act('start','start','caster')
    run('npc-add',save,'ally','Scout','Landing','guard')
    run('npc-side',save,'ally','party')
    act('join','recruit','ally')
    act('up','move','Ridge')
    run('npc',save,'fen',fail=True)
    run('npc-add',save,'fen','Duplicate','Ridge','guard',fail=True)


def contact():
    act('rollback','move','Gallery',1,3,fail=True)
    run('npc',save,'fen',fail=True)
    entry = act('enter','move','Gallery',1)
    assert local()=={'fen':11,'ves':11}
    assert not dm('checkpoint')['self']['combat']
    for word in ['Fen','Ves','moth-keepers']:
        assert word not in str([entry,dm('resume')])
    # Avoid first contact. Returning does not force discovery or draw again.
    act('avoid','move','Ridge')
    assert not local()
    act('return','move','Gallery')
    assert local()=={'fen':11,'ves':11} and not dm('expedition')['checks']
    assert not dm('facts','npc:fen')
    # Astra adjudicates conversation. Only the two participants hear this promise.
    talk = dm('act','talk','worker','check','persuasion','12','--dice','15')
    assert talk['success'] and talk==dm('receipt','talk')
    notes = save.with_suffix('.json')
    notes.write_text(json.dumps(dict(facts=[
        dict(kind='knowledge',key='agreement',value='Cross after dusk',audience=['npc:ves','player']),
        dict(kind='knowledge',key='motive',value='Private debt',audience=['npc:ves'])])))
    dm('remember','parley',notes)
    assert not dm('facts','npc:fen') and 'Private debt' not in str(dm('checkpoint'))
    act('fight','fight','fen',19,2)
    act('hit','cast','magic-missile fen',1,1,1)
    act('miss','npc-turn',None,1)
    act('retreat','withdraw','Ridge')
    assert not local() and not dm('checkpoint')['self']['combat']
    act('reunion','move','Gallery')
    assert local()=={'fen':5,'ves':11}
    assert len(dm('facts','npc:ves'))==2
    assert dm('resume')['surroundings']['knowledge']=={'agreement':'Cross after dusk'}
    run('npc-schedule',save,'ves','Ridge','0')
    assert local()=={'fen':5}
    act('wait','wait','5')
    assert 'in Ridge' in run('npc',save,'ves')
    act('meet','move','Ridge')
    assert local()=={'ves':11}
    assert 'Private debt' in str(dm('facts','npc:ves'))
    act('home','move','Landing')
    act('resupply','resupply')
    act('climb','move','Ridge')
    assert local()=={'ves':11}
    act('revisit','move','Gallery',6)
    assert local()=={'fen':5}
    act('second-fight','fight','fen',19,2)
    act('defeat','cast','magic-missile fen',1,1,1)
    act('leave-again','move','Ridge')
    act('check-site','move','Gallery')
    assert local()=={'fen':0}
    act('dead','fight','fen',19,2,fail=True)
    assert dm('expedition')['remaining']==1


def pause():
    act('enter','move','Gallery',6)
    act('down','move','Sump')
    act('delay','wait','10')
    act('invalid','move','Loft',1,4,fail=True)
    assert not local() and not dm('expedition')['leg']
    interrupted = act('pause','move','Loft',1)
    assert interrupted['interrupted'] and interrupted['elapsed']==600
    assert 'location' not in interrupted and 'Fen' not in str(interrupted)
    assert dm('resume')['surroundings']['location']=='Sump'
    assert 'in Sump' in run('npc',save,'ally')
    assert dm('expedition')['checked']==['Gallery']
    assert dm('expedition')['leg']==dict(to='Loft',remaining=600),dm('expedition')
    assert local()=={'fen':11,'ves':11}


def rests():
    grant(save,HILL)
    act('equip','equip',HILL)
    act('attune','attune',HILL)
    act('enter','move','Gallery',6)
    with sqlite3.connect(save) as db:
        db.execute('UPDATE play_state SET hp=3,slots_one=0')
    for key,action,target in [('short','short-rest','1'),('long','long-rest',None)]:
        cut = act(key,action,target,1)
        assert cut['elapsed']==1800 and cut['interrupted'] and 'dice' not in cut
        with sqlite3.connect(save) as db:
            assert db.execute('SELECT hp,hit_dice,slots_one,last_long_rest FROM play_state').fetchone()==(3,1,0,-1)
        assert '[attuning at next rest]' in run('inventory',save)
    assert len(local())==3
    # Exhaustion leaves checks active and permits normal recovery.
    done = act('finish','short-rest','1',1,1,2)
    assert done['elapsed']==3600 and done['hp']==7 and done['hitDice']==0
    assert '[attuned]' in run('inventory',save)
    assert act('full','long-rest',None,*([1]*16))['elapsed']==28800
    assert dm('resume')['self']['hp']==8 and len(local())==3


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    save = root/'base.sqlite'
    setup()
    base = save
    for name, test in [('contact',contact),('rest',rests),('route',pause)]:
        save = root/(name+'.sqlite')
        shutil.copyfile(base,save)
        test()
    other = root/'detour.sqlite'
    shutil.copyfile(save,other)
    act('bad','move','Landing',fail=True)
    complete = act('continue','move','Loft',1)
    assert complete['elapsed']==600 and complete['location']=='Loft'
    assert 'in Loft' in run('npc',save,'ally')
    assert not dm('expedition')['leg'] and local()=={'sol':11}
    assert dm('expedition')['checks'][0]['reason']=='entry'
    assert 'in Sump' in run('npc',save,'fen')
    save = other
    act('turn-back','move','Gallery')
    assert not dm('expedition')['leg']
    act('again','move','Sump')
    assert act('fresh','move','Loft',4,5)['elapsed']==1200
    with sqlite3.connect(save) as db:
        assert not db.execute('PRAGMA foreign_key_check').fetchall()
    # Two pauses on one leg with different NPC profiles.
    src = root/'alternate.json'
    doc = json.loads(fixture.read_text())
    policy = doc['treedaleExpedition']
    policy['routes'][4][2] = 4200
    policy['members'][-1]['profile'] = 'archmage'
    src.write_text(json.dumps(doc))
    save = root/'long.sqlite'
    run('init',save,src)
    run('actor-add',save,'worker','Guest','1','14','14','14','10','10','12')
    act('start','start')
    act('up','move','Ridge')
    act('enter','move','Gallery',5)
    for step, seconds in [('one',2400),('two',600)]:
        assert act(step,'move','Sump',1)['elapsed']==1800
        assert dm('expedition')['leg']['remaining']==seconds
    assert local()=={'fen':11,'ves':11,'sol':99}
    assert act('finish','move','Sump')['elapsed']==600 and not local()
    assert not dm('expedition')['leg']

    # Old M4 reservations cannot create people retroactively.
    del policy['members']
    src.write_text(json.dumps(doc))
    save = root/'old.sqlite'
    run('init',save,src)
    run('actor-add',save,'worker','Guest','1','14','14','14','10','10','12')
    act('start','start')
    act('up','move','Ridge')
    act('enter','move','Gallery',1)
    before = dm('expedition')
    with sqlite3.connect(save) as db:
        db.executescript('DROP TABLE expedition_member; DROP TABLE expedition_leg; PRAGMA user_version=74')
    run('dm',save,'expedition',fail=True)
    run('look',save)
    assert dm('expedition')==before and not local()
    assert dm('expedition')['remaining']==1
    with sqlite3.connect(save) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(81,)
    src = root/'bad.json'
    for i,patch in enumerate([{'profile':'missing'},{'id':'chain-spirit'},{'id':'ves'},
                              {'group':'unknown'},{'name':''},{'unknown':1}]):
        doc = json.loads(fixture.read_text())
        doc['treedaleExpedition']['members'][0].update(patch)
        src.write_text(json.dumps(doc))
        run('init',root/f'bad{i}.sqlite',src,fail=True)
    print('Private group contact, avoidance, parley, combat, reunion, route and rest interruptions passed.')
