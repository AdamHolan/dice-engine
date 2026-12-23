"""Two independent walks through extended pins. Every call reopens the save."""
from pathlib import Path
import json
import sqlite3
import sys
import tempfile

from smoke import BIN

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from rehearsal import Rehearsal


def walk(root,shore):
    name,turn,end=('Shore','Bend','Beach') if shore else ('Market','Corner','Lane')
    t=Rehearsal(BIN,root/(name+'.sqlite'),'guest')
    path=root/'world.json'
    world=json.loads((ROOT/'fixtures/independent.odm.workshop').read_text())
    world['treedaleStart']['location']=name
    world['locations']=[dict(ref='home',name=name,connections=[])]
    path.write_text(json.dumps(world))
    t.run('init',path)
    def area(label,x):
        return dict(id=label.lower(),name=label,x=x,y=1,width=4,height=4)
    def scene(title):
        return dict(schema_version=1,scene_id=title.lower(),revision=1,location=title,
                    description='Outside.',ambient_light=True,objects=[],
                    layout=dict(start_area='gate',areas=[area('Gate',1)],links=[],entrances=[],placements=[]))
    pin=scene(name)
    pin['objects']=[dict(id='post',name='Post',description='Painted.')]
    pin['layout'].update(placements=[dict(object='post',area='gate')],
                         discoveries=[dict(object='post',dc=1,detail='Small marks.')])
    path.write_text(json.dumps(pin))
    t.run('scene-prepare',path)
    t.run('actor-add','guest','Walker','1','14','14','16','14','10','10','investigation')
    t.act('start','start')
    if not shore:
        t.run('npc-add','pip','Pip',name,'guard')
        t.run('npc-side','pip','party')
        t.act('join','recruit','pip')
    t.act('find','investigate','player prop:post','--dice','20')
    def clock():
        with sqlite3.connect(t.save) as db:
            return db.execute('SELECT seconds FROM play_state').fetchone()[0]
    before=clock()
    side=scene(end)
    side['layout']['entrances']=[dict(destination=name,area='gate')]
    layout=dict(areas=[area(turn,5)],links=[{'from':'gate','to':turn.lower()}],
                entrances=[dict(destination=end,area=turn.lower())],placements=[dict(object='rock',area=turn.lower())])
    doc=dict(scene_id=name.lower(),revision=1,add=dict(layout=layout,objects=[dict(id='rock',name='Rock',description='Grey.')]),
             scene=side,seconds=37,die=6)
    def reject(**patch):
        t.run('dm','expand','wrong','-',doc=dict(doc,**patch),fail=True)
    reject(revision=2)
    reject(scene_id='not-here')
    reject(seconds=0)
    reject(add=dict(layout=dict(layout,links=[{'from':'gate','to':'gate'}])))
    reject(add=dict(doc['add'],objects=[pin['objects'][0]]))
    reject(scene=dict(side,layout=dict(side['layout'],entrances=[dict(destination=end,area='gate')])))
    t.run('dm','expand','start','-',doc=doc,fail=True)
    reject(add=dict(description='overwrite'))
    reject(scene=dict(side,location=name))
    reject(npcs=[dict(id='g',name='G',hp=6,profile='guard')]*2)
    for fields in [dict(areas=[area(turn,2)]),dict(links=[]),dict(placements=[]),dict(links=[{'from':'gate','to':'ghost'}])]:
        reject(add=dict(doc['add'],layout=dict(layout,**fields)))
    result=t.dm('expand','walk','-',doc=doc)
    assert 1<=result['roll']<=6 and result==t.dm('receipt','walk')
    t.run('dm','expand','walk','-',doc=dict(doc,seconds=44),fail=True)
    assert clock()==before and turn in t.run('look')
    assert 'Small marks.' in str(t.dm('facts','player'))
    assert 'prop:post' in str(t.dm('survey','player'))
    t.run('dm','act','early','guest','move',end,fail=True)
    t.act('turn','approach',turn.lower())
    assert 'You are in '+turn in t.run('look') and clock()==before+6
    survey=t.dm('survey','player')
    assert 'prop:rock' in str(survey) and 'prop:post' not in str(survey)
    t.act('away','move',end)
    assert 'prop:post' not in str(t.dm('survey','player')) and clock()==before+43
    if not shore:
        assert end in t.run('npc','pip')
    assert result==t.dm('expand','walk','-',doc=doc)
    t.act('return','move',name)
    assert 'You are in '+turn in t.run('look') and clock()==before+80
    t.act('home','approach','gate')
    assert 'prop:post' in str(t.dm('survey','player')) and 'Small marks.' in str(t.dm('facts','player'))
    assert json.loads(t.run('scene-draft',name.lower()))['layout']['areas']==pin['layout']['areas']+layout['areas']
    with sqlite3.connect(t.save) as db:
        assert json.loads(db.execute('SELECT original FROM scene_expansion').fetchone()[0])==pin
        assert not db.execute('PRAGMA foreign_key_check').fetchall()

    # A second delta uses the same pin, then survives native combat reload.
    body='gray-jelly' if shore else 'bombardier-beetle'
    doc2=dict(scene_id=name.lower(),revision=1,npcs=[dict(id='foe',name='Foe',profile=body,hp=10)])
    t.dm('expand','contact','-',doc=doc2)
    t.act('meet','fight','foe','--dice','1','20')
    faces=['2','3'] if shore else ['3']
    hit=t.act('hit','enemy-melee','--dice','18',*faces)
    assert hit['hpDelta']==(-5 if shore else -3),hit
    assert result==t.dm('expand','walk','-',doc=doc)
    assert t.state()['self']['hp']==(4 if shore else 6)


with tempfile.TemporaryDirectory() as tmp:
    for shore in (True,False):
        walk(Path(tmp),shore)
print('Runtime scene expansion, retry, rollback and both return walks passed.')
