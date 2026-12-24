"""M14. Pressure, split arrivals, legal reunion and durable reset across CLI calls."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, run, digest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from rehearsal import Rehearsal

SOURCE = ROOT/'fixtures/pressure.odm.workshop'


def document():
    return json.loads(SOURCE.read_text())


def setup(key, doc=None):
    t = Rehearsal(BIN, root/(key+'.sqlite'), 'guest')
    source = root/(key+'.json')
    source.write_text(json.dumps(doc or document()))
    t.run('init', source)
    t.run('actor-add','guest','Walker','1','14','14','16','10','10','10')
    t.act('start','start')
    for actor in ('pip','ash'):
        t.run('npc-add',actor,actor.title(),'Yard','guard')
        t.run('npc-side',actor,'party')
        t.act('join-'+actor,'recruit',actor)
    t.act('stay','stay','ash')
    return t


def reject(t,key,to,*faces):
    extra = ['--dice',*map(str,faces)] if faces else []
    t.run('dm','act',key,'guest','move',to,*extra,fail=True)


def move(t,key,to,*faces):
    extra = ['--dice',*map(str,faces)] if faces else []
    return t.act(key,'move',to,*extra)


def invalid():
    plate = document()['treedalePressure']['plates'][0]
    for i,patch in enumerate([
        dict(playerLb=0),dict(followersLb={'bad id':1}),dict(followersLb={'pip':True}),
        *[dict(followersLb={"pip":w}) for w in [
            {},dict(bodyLb=58),dict(bodyLb=True,carriedLb=1),dict(bodyLb=50,carriedLb=False),
            dict(bodyLb=0,carriedLb=4),dict(bodyLb=55,carriedLb=-1),dict(bodyLb=55,carriedLb=0.001),
            dict(bodyLb=100000,carriedLb=1),dict(bodyLb=50,carriedLb=9,other=0)]],
        dict(plates=[]),dict(extra=1),dict(plates=[plate,['Gallery','Yard',*plate[2:]]]),
        dict(plates=[['Yard','Sump','Gallery',200,12,2,10]]),
        *[dict(plates=[[v if j==k else orig for j,orig in enumerate(plate)]])
          for k,v in [(1,'Unknown'),(2,'Missing'),(2,'Yard'),(3,False),(4,31),(5,0),(6,-1)]],
        None
    ]):
        doc=document()
        if patch is None:
            doc['treedaleWater']=dict(channels=[['Yard','Gallery',20,20]],craft=[])
        else:
            doc['treedalePressure'].update(patch)
        p=root/'bad.json'
        p.write_text(json.dumps(doc))
        save=root/f'bad-{i}.sqlite'
        run('init',save,p,fail=True)
        run('init',save,SOURCE)


def threshold():
    t=setup('unweighed')
    t.run('play-json','opaque','guest','grant-unidentified','Wrapped parcel')
    reject(t,'unknown','Gallery')
    t=setup('light')
    t.act('cache','remove-item','Dagger|1')
    assert 'pressure' not in move(t,'go','Gallery')
    assert t.dm('pressure')['results']==[] and t.dm('pressure')['plates'][0]['remaining']==0
    assert 'in Yard' in t.run('npc','ash')
    assert 'in Gallery' in t.run('npc','pip')
    doc=document()
    del doc['treedalePressure']['followersLb']['pip']
    t=setup('missing',doc)
    reject(t,'unknown','Gallery')
    t.act('wait-here','stay','pip')
    assert 'pressure' not in move(t,'safe','Gallery')


def companion_load():
    doc=document()
    weights=doc["treedalePressure"]["followersLb"]
    weights["pip"]=dict(bodyLb=55,carriedLb=3.99)
    t=setup("below",doc)
    assert "pressure" not in move(t,"go","Gallery")
    weights["pip"]["carriedLb"]=4
    t=setup("exact",doc)
    move(t,"go","Gallery",20,20)
    assert [r["loadLb"] for r in t.dm("pressure","go")["results"]]==[200,200]
    weights["pip"]["carriedLb"]=4.25
    t=setup("mixed",doc)
    t.act("resume","follow","ash")
    move(t,"go","Gallery",20,20,20)
    assert [r["loadLb"] for r in t.dm("pressure","go")["results"]]==[295.25]*3
    t=setup("staying",doc)
    t.act("hold","stay","pip")
    assert "pressure" not in move(t,"go","Gallery")
    weights["pip"]=dict(bodyLb=59,carriedLb=0)
    t=setup("empty",doc)
    move(t,"go","Gallery",20,20)
    assert len(t.dm("pressure","go")["results"])==2


def split():
    t=setup('split')
    for faces in [(1,), (1,2,7), (1,2,3), (1,2,3,1,4), (1,2,3,20,2)]:
        reject(t,'go','Gallery',*faces)
    assert not t.dm('pressure')['results']
    receipt=move(t,'go','Gallery',1,2,3,20)
    assert receipt['location']=='Sump' and receipt['hpDelta']==-5
    assert receipt['pressure']==dict(dexTotal=3,fell=True)
    assert t.state()['self']['hp']==4
    assert all(x['order']=='stay' for x in t.state()['party'])
    assert 'in Gallery' in t.run('npc','pip') and 'in Yard' in t.run('npc','ash')
    report=t.dm('pressure','go')
    assert report['plates'][0]['remaining']==600
    assert [(r['actor'],r['loadLb'],r['damage'],r['location']) for r in report['results']]==[
        ('@player',200,5,'Sump'),('pip',200,0,'Gallery')]
    assert all(x not in str(receipt)+str(t.state()) for x in ('thresholdLb','loadLb','@player','remaining','Gallery'))
    t.run('dm','act','remote','guest','follow','pip',fail=True)
    t.run('npc-schedule','pip','Yard','0',fail=True)
    reject(t,'climb','Yard')
    climbed=Rehearsal(BIN,root/'ascent.sqlite','guest')
    climbed.save.write_bytes(t.save.read_bytes())
    climbed.run('dm','act','wrong','guest','finish-ascent','Steps',fail=True)
    climbed.act('lip','finish-ascent','Gallery')
    assert climbed.state()['surroundings']['location']=='Gallery'
    climbed.act('rejoin','follow','pip')
    climbed.run('dm','act','repeat','guest','finish-ascent','Yard',fail=True)
    expired=Rehearsal(BIN,root/'expired.sqlite','guest')
    expired.save.write_bytes(t.save.read_bytes())
    expired.act('reset','wait','10')
    expired.run('dm','act','closed','guest','finish-ascent','Gallery',fail=True)
    move(t,'ladder','Steps')
    move(t,'return','Gallery')
    t.act('rejoin','follow','pip')
    assert t.dm('pressure','go')['results']==report['results']
    assert receipt==move(t,'go','Gallery',1,2,3,20)
    assert t.state()['surroundings']['location']=='Gallery'
    t.act('pause','wait','7')
    assert t.dm('pressure')['plates'][0]['remaining']==60
    reject(t,'early','Yard')
    t.act('reset','wait','1')
    assert t.dm('pressure')['plates'][0]['remaining']==0
    back=move(t,'back','Yard',10,11)
    assert back['pressure']==dict(dexTotal=12,fell=False)
    assert 'in Yard' in t.run('npc','pip')
    assert t.dm('pressure')['plates'][0]['remaining']==600


def follower():
    t=setup('remote')
    result=move(t,'go','Gallery',18,1,2,3)
    assert result['location']=='Gallery' and not result['pressure']['fell']
    assert 'Sump' not in str(result)+str(t.state())
    assert 'HP 6/11' in t.run('npc','pip') and 'in Sump' in t.run('npc','pip')
    t.run('npc-schedule','ash','Steps','0',fail=True)
    t.run('npc-schedule','pip','Steps','1',fail=True)
    assert t.dm('pressure')['separated']==[dict(actor='pip',hp=6,location='Sump',travelingTo=None)]
    t.run('npc-schedule','pip','Steps','0')
    assert t.dm('pressure')['separated']==[dict(actor='pip',hp=6,location=None,travelingTo='Steps')]
    t.act('pause','wait','1')
    assert 'in Steps' in t.run('npc','pip')
    t.run('npc-schedule','pip','Gallery','0')
    t.act('reunion','wait','1')
    assert 'HP 6/11' in t.run('npc','pip')
    t.act('follow','follow','pip')
    t.run('npc-schedule','pip','Steps','0',fail=True)
    assert not t.dm('pressure')['separated']
    t.act('park','stay','pip')
    move(t,'apart','Steps')
    t.run('npc-schedule','pip','Steps','0',fail=True)
    t=setup('resistant')
    t.run('npc-defense','pip','bludgeoning','resistance')
    move(t,'go','Gallery',18,1,2,3)
    assert 'HP 9/11' in t.run('npc','pip')
    assert next(r for r in t.dm('pressure')['results'] if r['actor']=='pip')['damage']==2
    t=setup('casualty')
    move(t,'go','Gallery',20,1,6,6)
    assert 'HP 0/11' in t.run('npc','pip') and 'in Sump' in t.run('npc','pip')
    t.run('npc-schedule','pip','Steps','0',fail=True)
    t=setup('together')
    move(t,'go','Gallery',1,1,1,1,1,1)
    assert 'Travel order: follow' in t.run('npc','pip')
    move(t,'leave','Steps')
    assert 'in Steps' in t.run('npc','pip')


def multiple():
    doc=document()
    doc['treedalePressure']['plates'].append(['Gallery','Steps','Sump',140,14,1,90])
    t=setup('three',doc)
    t.act('all','follow','ash')
    # Player, then Ash and Pip in ID order. A failed later save must undo
    # prior HP changes, movement, separation and reset state.
    reject(t,'go','Gallery',20,1,2,2,1,2)
    move(t,'go','Gallery',20,1,2,2,20)
    rows=t.dm('pressure')['results']
    assert [(r['actor'],r['loadLb'],r['location']) for r in rows]==[
        ('@player',295,'Gallery'),('ash',295,'Sump'),('pip',295,'Gallery')]
    assert 'HP 7/11' in t.run('npc','ash')
    move(t,'again','Steps',20,20)
    assert sorted(p['remaining'] for p in t.dm('pressure')['plates'])==[90,540]
    assert len(t.dm('pressure','go')['results'])==3
    t=setup('down')
    fall=move(t,'go','Gallery',1,6,6,20)
    assert fall['hp']==0 and t.state()['surroundings']['location']=='Sump'
    reject(t,'down','Steps')
    t.act('recover','death-save','--dice','20')
    assert t.state()['self']['hp']==1
    assert move(t,'exit','Steps')['location']=='Steps'


def interrupted():
    doc=document()
    doc['treedaleStart']['location']='Steps'
    doc['treedalePressure']['plates']=[['Yard','Gallery','Sump',140,15,1,45]]
    doc['treedaleExpedition']=dict(turnSeconds=60,checkEvery=1,die=6,
        routes=[['Yard','Gallery',90]],areas={'Yard':False,'Gallery':True,'Sump':True},pool=['signal'])
    # Approach from the base, then cross alone.
    t=Rehearsal(BIN,root/'clock.sqlite','guest')
    src=root/'clock.json'
    src.write_text(json.dumps(doc))
    t.run('init',src)
    t.run('actor-add','guest','Walker','1','14','14','16','10','10','10')
    t.act('start','start')
    move(t,'yard','Yard')
    stop=move(t,'pause','Gallery',1)
    assert stop['interrupted'] and 'pressure' not in stop
    assert t.dm('pressure')['plates'][0]['remaining']==0
    assert t.dm('expedition')['leg']['remaining']==30
    reject(t,'finish','Gallery',10,2)
    fall=move(t,'finish','Gallery',10,2,6)
    assert fall['elapsed']==30 and fall['location']=='Sump' and fall['hpDelta']==-2
    assert t.dm('pressure')['plates'][0]['remaining']==45
    report=t.dm('expedition','finish')
    assert report['checked']==['Sump'] and report['checks'][0]['place']=='Sump'
    assert not report['leg']


def upgrade():
    t=setup('old')
    with sqlite3.connect(t.save) as db:
        db.executescript('DROP TABLE travel_separation; DROP TABLE pressure_result; DROP TABLE pressure_plate; DROP TABLE pressure_mass; PRAGMA user_version=79')
    before=digest(t.save)
    run('dm',t.save,'pressure',fail=True)
    assert digest(t.save)==before
    t.run('look')
    assert not t.dm('pressure')['plates']
    assert 'pressure' not in move(t,'go','Gallery')
    with sqlite3.connect(t.save) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(82,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    invalid()
    threshold()
    companion_load()
    split()
    follower()
    multiple()
    interrupted()
    upgrade()
print('Pressure load, split parties, private outcomes, independent reunion, reset, interruption and upgrade passed.')
