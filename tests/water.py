"""Two channels, several ways home, one persistent boat per craft ID."""
import json
from pathlib import Path
import shutil
import sqlite3
import sys
import tempfile
from smoke import BIN, run, digest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from rehearsal import Rehearsal

FIX=ROOT/'fixtures/channels'
SOURCE=FIX/'world.odm.workshop'


def water():
    return trial.dm('look','water')


def crossing(key,target,*faces):
    extra=['--dice',*map(str,faces)] if faces else []
    return trial.act(key,'cross',target,*extra)


def reject(key,action,target,*extra):
    trial.run('dm','act',key,'guest',action,target,*extra,fail=True)


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    for i,change in enumerate([
        dict(channels=[]),dict(craft=['["punt","West Landing",2,2]']),dict(extra=True),dict(craft=[['swim','West Landing',1,2]]),
        dict(channels=[['West Landing','East Jetty',5,5]]),
        dict(channels=[['West Landing','Gravel Bar',0,3]]),
        dict(channels=[['West Landing','Gravel Bar',True,5]]),
        dict(craft=[['punt','Bad',1,2]]),dict(craft=[['one','West Landing',1,2]]*2)
    ]):
        doc=json.loads(SOURCE.read_text())
        doc['treedaleWater'].update(change)
        p=root/'bad.json'
        p.write_text(json.dumps(doc))
        run('init',root/f'bad{i}.sqlite',p,fail=True)
    # A route cannot simultaneously be timed for walking and water.
    doc=json.loads(SOURCE.read_text())
    doc['treedaleExpedition']['routes']=[['Gravel Bar','West Landing',60]]
    p.write_text(json.dumps(doc))
    run('init',root/'conflict.sqlite',p,fail=True)
    # A second configuration allows only swimming and has no encounter clock.
    del doc['treedaleExpedition']
    del doc['npcs']
    doc['treedaleWater']['craft']=[]
    p.write_text(json.dumps(doc))
    trial=Rehearsal(BIN,root/'solo.sqlite','guest')
    sheet=['Guest','1','14','14','12','10','10','12']
    trial.prepare_world(p,sorted(FIX.glob('*.json')),sheet)
    trial.act('dock','approach','dock')
    reject('phantom','cross','punt Gravel Bar')
    assert crossing('out','swim Gravel Bar')['elapsed']==180
    assert crossing('back','swim West Landing')['elapsed']==180
    assert not water()['craft']

    save=root/'base.sqlite'
    trial=Rehearsal(BIN,save,'guest')
    trial.prepare_world(SOURCE,sorted(FIX.glob('*.json')),sheet)
    assert water()['channels']==[dict(to='Gravel Bar',rowSeconds=90,swimSeconds=180,area='dock')]
    trial.run('npc-schedule','ferrier','Gravel Bar','0',fail=True)
    trial.run('npc-side','ferrier','party')
    trial.act('join','recruit','ferrier')
    reject('remote','cross','swim Gravel Bar')
    trial.act('dock','approach','dock')
    reject('walk','move','Gravel Bar')
    reject('small','cross','coracle Gravel Bar')
    solo=Rehearsal(BIN,root/'solo-boat.sqlite','guest')
    shutil.copyfile(save,solo.save)
    solo.act('stay','stay','ferrier')
    assert solo.act('out','cross','coracle Gravel Bar')['crossing']['travelers']==1
    assert 'in West Landing' in solo.run('npc','ferrier')
    reject('heavy','cross','punt Gravel Bar')
    trial.act('cache','remove-item','Dagger|1')
    drop=dict(kind='drop',key='dagger',audience=['player'],event='cache',scene='west-landing',
              revision=1,area='dock',value=dict(item='Dagger',where='Under the boards',recoverable=True))
    trial.dm('remember','cache-note','-',doc={'facts':[drop]})
    reject('rollback','cross','punt Gravel Bar','--dice','4')
    assert len(water()['craft'])==2
    first=crossing('row','punt Gravel Bar')
    assert first['elapsed']==90 and first['crossing']==dict(method='punt',travelers=2)
    assert 'in Gravel Bar' in trial.run('npc','ferrier')
    reject('absent','cross','coracle East Jetty')
    trial.act('stay','stay','ferrier')
    paused=crossing('contact','punt East Jetty',1)
    assert paused['interrupted'] and paused['elapsed']==120
    assert trial.state()['surroundings']['location']=='Gravel Bar'
    assert water()['progress']==dict(method='punt',to='East Jetty',remaining=40)
    assert water()['craft']==[dict(id='punt',seats=2,cargoLb=2)]
    assert 'oyster-divers' not in str(paused)
    before=digest(save)
    for choice in ('finish','retreat','switch','new-party'):
        branch=root/(choice+'.sqlite')
        shutil.copyfile(save,branch)
        trial=Rehearsal(BIN,branch,'guest')
        assert crossing('contact','punt East Jetty',1)==paused
        assert water()['progress']['remaining']==40
        if choice=='new-party':
            trial.act('bring','follow','ferrier')
            assert water()['progress'] is None
            assert crossing('with-rin','punt East Jetty',6)['elapsed']==160
            assert 'in East Jetty' in trial.run('npc','ferrier')
            assert digest(save)==before
            continue
        if choice=='finish':
            assert crossing('finish','punt East Jetty')['elapsed']==40
            assert water()['craft'][0]['id']=='punt'
            assert 'in Gravel Bar' in trial.run('npc','ferrier')
            assert crossing('return','swim Gravel Bar')['elapsed']==300
            assert not water()['craft']
            reject('summon','cross','punt West Landing')
        elif choice=='switch':
            assert crossing('swim','swim East Jetty',5,5)['elapsed']==300
            assert not water()['craft']
            crossing('back','swim Gravel Bar')
            assert water()['craft'][0]['id']=='punt'
        assert choice=='retreat' or water()['progress'] is None
        trial.act('follow','follow','ferrier')
        reject('pickup','recover-drop','dagger')
        method='swim' if choice=='finish' else 'punt'
        faces={'finish':[6],'retreat':[],'switch':[6]}[choice]
        home=crossing('home',method+' West Landing',*faces)
        assert home['area']=='dock' and home['crossing']['travelers']==2
        assert water()['progress'] is None
        assert len(water()['craft'])==(1 if choice=='finish' else 2)
        assert 'in West Landing' in trial.run('npc','ferrier')
        assert trial.act('retrieve','recover-drop','dagger')['items']==[['Dagger',1]]
        reject('twice','recover-drop','dagger')
        assert digest(save)==before
        with sqlite3.connect(branch) as db:
            assert not db.execute('PRAGMA foreign_key_check').fetchall()
        print(choice,trial.state()['time'],[c['id'] for c in water()['craft']])

    # A second interruption replaces the earlier leg. On a draw at the
    # exact end of the last leg the party and craft must both arrive.
    doc=json.loads(SOURCE.read_text())
    doc['treedaleExpedition']['pool']=['one','two','three']
    doc['treedaleWater']['channels'][1][2]=360
    doc['treedaleWater']['craft'][0][3]=3
    p.write_text(json.dumps(doc))
    trial=Rehearsal(BIN,root/'repeated.sqlite','guest')
    trial.prepare_world(p,sorted(FIX.glob('*.json')),sheet)
    trial.act('dock','approach','dock')
    crossing('first','punt Gravel Bar')
    for key,remaining in [('one',240),('two',120)]:
        assert crossing(key,'punt East Jetty',1)['interrupted']
        assert water()['progress']['remaining']==remaining
        assert water()['craft'][0]['id']=='punt'
    arrival=crossing('three','punt East Jetty',1)
    assert arrival['location']=='East Jetty' and arrival['elapsed']==120 and not arrival.get('interrupted')
    assert water()['progress'] is None and water()['craft'][0]['id']=='punt'

    old=root/'prior.sqlite'
    run('init',old,FIX.parent/'independent.odm.workshop')
    run('actor-add',old,'guest','Guest','1','14','14','12','10','10','12')
    run('play',old,'begin','guest','start')
    with sqlite3.connect(old) as db:
        db.executescript('DROP TABLE water_progress; DROP TABLE water_channel; DROP TABLE water_craft; PRAGMA user_version=76')
    run('dm',old,'resume',fail=True)
    run('look',old)
    assert json.loads(run('dm',old,'look','water'))['channels']==[]
    run('play',old,'normal','guest','move','North Track')
    with sqlite3.connect(old) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(82,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()
    print('Two channels, load, party changes, interrupted travel, migration and isolated returns passed.')
