"""CA1. Disposable local and tactical area maps, with fresh CLI processes."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile
from smoke import BIN

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from rehearsal import Rehearsal


def fight(name, tactical=False, pair=False):
    t = Rehearsal(BIN, root/(name+'.sqlite'), 'guest')
    path = root/'world.json'
    world = json.loads((ROOT/'fixtures/independent.odm.workshop').read_text())
    world['treedaleStart']['location'] = 'Hill'
    world['locations'] = [dict(ref='home', name='Hill', connections=[])]
    path.write_text(json.dumps(world))
    t.run('init',path)
    layout = dict(start_area='yard', entrances=[], placements=[],
                  areas=[dict(id=k,name=k,x=x,y=1,width=5,height=9)
                         for k,x in [('yard',1),('lane',6),('gate',11)]],
                  links=[{'from':'yard','to':'lane'},{'from':'lane','to':'gate'}])
    if tactical:
        layout['tactical'] = dict(width=15,height=9,feet_per_square=5,features=[])
    objects=[]
    if name=='blocked':
        layout['links'][0]['blocked_by']='crate'
        layout['placements'].append(dict(object='crate', area='yard'))
        objects.append(dict(id='crate',name='Crate',description='Wooden crate.',weight_lb=20))
    path.write_text(json.dumps(dict(schema_version=1, scene_id='hill', revision=1,
                    location='Hill', description='Outside.', ambient_light=True,
                    objects=objects, layout=layout)))
    t.run('scene-prepare',path)
    t.run('actor-add','guest','Walker','2','16','14','14','10','12','8')
    t.act('start','start','fighter athletics perception defense')
    t.run('npc-add','watch','Watch','Hill','guard')
    t.run('npc-goal','watch','hold')
    if pair:
        t.run('npc-add','other','Other','Hill','guard')
        t.run('npc-goal','other','hunt')
        t.act('fight','fight','watch,other','--dice','19','2','1')
    else:
        t.act('fight','fight','watch','--dice','19','2')
    return t


def reject(t,*args):
    t.run('dm','act','invalid','guest',*args,fail=True)


def position(t, x, enemy, remaining=6):
    with sqlite3.connect(t.save) as db:
        db.execute('UPDATE encounter_fighter SET x=?,y=4,remaining=? WHERE seat=0',(x,remaining))
        db.execute('UPDATE encounter_fighter SET x=?,y=4 WHERE seat=1',(enemy,))


def local():
    t=fight('local')
    reject(t,'approach','lane')
    position(t,15,11,0)
    reject(t,'approach','lane')
    position(t,15,11)
    reject(t,'approach','gate')
    reject(t,'break-contact')
    out=t.act('cross','approach','lane')
    assert not out['combat'] and out['contactBroken'] and out['area']=='lane' and out['elapsed']==6
    t.state()
    reject(t,'fight','watch','--dice','18','1')
    t.act('return','approach','yard')
    t.act('again','fight','watch','--dice','19','1')
    with sqlite3.connect(t.save) as db:
        assert db.execute('SELECT x,y FROM encounter_fighter WHERE seat=1').fetchone()==(11,4)
    t=fight('blocked')
    position(t,15,11)
    reject(t,'approach','lane')
    t=fight('fall')
    position(t,15,14)
    with sqlite3.connect(t.save) as db:
        db.execute('UPDATE play_state SET hp=1')
    out=t.act('hit','approach','lane','--dice','19','2')
    assert 'contactBroken' not in out and out['hpDelta']==-1 and out['combat'],out
    with sqlite3.connect(t.save) as db:
        assert db.execute('SELECT current_area FROM scene_map').fetchone()==('yard',)
        assert not db.execute('SELECT * FROM scout_position').fetchall()
    t=fight('pursuit',pair=True)
    position(t,15,11)
    t.act('safe','disengage')
    reject(t,'approach','lane')
    for safe in (True,False):
        t=fight('reaction'+str(safe))
        position(t,15,14)
        if safe:
            t.act('safe','disengage')
        out=t.act('cross','approach','lane',*(() if safe else ('--dice','1')))
        assert out['contactBroken']


def tactical():
    t=fight('tactical',True)
    position(t,4,3)
    reject(t,'break-contact')
    reject(t,'approach','gate')
    out=t.act('cross','approach','lane','--dice','1')
    assert out['combat'] and out['area']=='lane' and out['elapsed']==0,out
    with sqlite3.connect(t.save) as db:
        assert db.execute('SELECT x,remaining FROM encounter_fighter WHERE seat=0').fetchone()==(6,4)
        assert db.execute('SELECT reaction FROM encounter_fighter WHERE seat=1').fetchone()==(0,)
    out=t.act('leave','break-contact')
    assert out['contactBroken'] and not out['combat'] and out['elapsed']==6
    t.state()
    with sqlite3.connect(t.save) as db:
        assert db.execute('SELECT area,x,y FROM scout_position WHERE npc="watch"').fetchone()==('yard',3,4)
    t.act('again','fight','watch','--dice','19','1')
    with sqlite3.connect(t.save) as db:
        assert db.execute('SELECT x,y FROM encounter_fighter WHERE seat=1').fetchone()==(3,4)
        assert db.execute('SELECT x FROM encounter_fighter WHERE seat=0').fetchone()==(6,)
    t=fight('short',True)
    position(t,4,3,1)
    reject(t,'approach','lane')
    t=fight('chase',True)
    position(t,4,3)
    t.run('npc-goal','watch','hunt')
    t.act('safe','disengage')
    assert t.act('cross','approach','lane')['combat']
    reject(t,'break-contact')
    t.act('end','end-turn')
    reject(t,'approach','yard')


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    local()
    tactical()
print('Local and tactical crossings, contact, pursuit, opportunity attacks, re-entry and replay passed.')
