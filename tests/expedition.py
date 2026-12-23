"""Fresh-process expedition timing, hidden checks and shared route costs."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import digest, run

fixture = Path(__file__).resolve().parents[1]/'fixtures'/'expedition.odm.workshop'


def dm(*args):
    return json.loads(run('dm', save, *args))


def act(key, action, target=None, *faces, fail=False):
    args = ['dm',save,'act',key,'guest',action]
    if target is not None:
        args.append(target)
    if faces:
        args.extend(['--dice',*map(str,faces)])
    before = digest(save)
    result = run(*args,fail=fail)
    if fail:
        assert digest(save)==before
        return
    assert all(word not in result for word in ('moth-keepers','lost-surveyor','periodic','checks'))
    return json.loads(result)


def report(*args):
    before = digest(save)
    state = dm('expedition',*args)
    assert before==digest(save)
    return state


def start(source):
    run('init',save,source)
    run('actor-add',save,'guest','Guest','1','14','14','12','10','10','12')
    act('start','start')


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    save = root/'tour.sqlite'
    start(fixture)
    act('early','resupply',fail=True)
    for role in ['ally','runner','sender','rival']:
        run('npc-add',save,role,role,'Landing','guard')
    run('npc-side',save,'ally','party')
    act('join','recruit','ally')
    run('npc-schedule',save,'runner','Ridge','0')
    run('npc-purse',save,'sender','30')
    run('offer-delivery',save,'task','Supplies','sender','rival','Ridge','10','120')
    act('decline','decline-job','task')
    act('wait','wait','2')
    for key in ('runner','rival'):
        assert 'on the road' in run('npc',save,key)
    crossing = act('up','move','Ridge')
    assert crossing['elapsed']==720 and crossing['day']==2
    for key in ('runner','rival','ally'):
        assert 'in Ridge' in run('npc',save,key)
    act('lost','move','Sump',fail=True)
    act('bad','move','Gallery',7,fail=True)
    act('extra','move','Gallery',1,2,fail=True)
    assert report()['remaining']==2 and report()['checked']==[]
    assert 'in Ridge' in run('npc',save,'ally')
    arrival = act('enter','move','Gallery',5)
    assert arrival==dm('receipt','enter')==act('enter','move','Gallery',5)
    assert report()['checks']==[dict(at=86940,place='Gallery',reason='entry',face=5,group=None)]
    assert report()['nextIn']==1800
    act('wrong','resupply',fail=True)
    act('lower','move','Sump')
    assert report()['turns']==1 and report()['checks']==[]
    act('missing','move','Loft',1,fail=True)
    assert report()['remaining']==2
    rolled = act('higher','move','Loft',1,4)
    both = report()
    assert both['checks']==[dict(at=88740,place='Sump',reason='periodic',face=1,group='moth-keepers'),
                            dict(at=88740,place='Loft',reason='entry',face=4,group=None)]
    assert rolled==act('higher','move','Loft',1,4) and both==report()
    assert 'dice' not in rolled and 'moth-keepers' not in str(dm('checkpoint'))
    act('backtrack','move','Gallery')
    assert report()['checks']==[] and report()['partialSeconds']==120
    assert report()['lastDraw']=='higher'
    act('leave','move','Ridge')
    assert act('down','move','Landing')['elapsed']==480
    act('outside','wait','10')
    assert report()['partialSeconds']==420 and report()['visit']==1
    act('up2','move','Ridge')
    act('unrested','move','Gallery')
    assert report()['checks']==[]
    act('leave2','move','Ridge')
    act('down2','move','Landing')
    resupply = act('new','resupply')
    assert act('new','resupply')==resupply
    act('twice','resupply',fail=True)
    assert report()['visit']==2 and report()['remaining']==1 and report()['checked']==[]
    assert report()['nextIn']==1800 and report()['turns']==0
    act('up3','move','Ridge')
    act('new-entry','move','Gallery',2)
    assert report()['checks'][0]['reason']=='entry'
    act('partial','wait','7')
    interrupted = act('long','wait-until','06:00',6,1)
    assert interrupted['elapsed']==3180 and report()['turns']==6
    assert [c['group'] for c in report()['checks']]==[None,'lost-surveyor']
    assert report()['remaining']==0
    act('empty','move','Loft',1)
    assert report()['checks'][0]['group'] is None
    assert report('higher')['checks']==both['checks']
    assert 'in Loft' in run('npc',save,'ally')
    with sqlite3.connect(save) as db:
        assert db.execute('SELECT count(draw) FROM expedition_check').fetchone()==(2,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()

    # Hidden checks do not share the public rest dice log.
    rest = dm('act','rest','guest','short-rest','0','--dice','3','6')
    assert 'dice' not in rest and [r['face'] for r in report()['checks']]==[3,6]

    # A different ruleset, a default edge and one quiet area.
    src = root/'variant.json'
    data = json.loads(fixture.read_text())
    cfg = data['treedaleExpedition']
    del cfg['members']
    cfg.update(turnSeconds=120,checkEvery=2,die=4,areas={'Ridge':False},routes=[],pool=['party-a'])
    src.write_text(json.dumps(data))
    save = root/'variant.sqlite'
    start(src)
    src.unlink()
    assert act('default','move','Ridge')['elapsed']==60
    act('wrong-face','wait','10',5,fail=True)
    assert act('watch','wait','10',1)['elapsed']==240
    assert report()['remaining']==0
    assert act('spent','wait','10',1,1)['elapsed']==600
    assert report()['nextIn']==120 and len(report()['checks'])==2

    for n,patch in enumerate([dict(base="Gallery",areas={"Landing":True}),dict(base=1),dict(base=None),dict(base="Missing"),dict(base="Ridge"),dict(turnSeconds=0),dict(checkEvery=True),dict(die=21),
            dict(pool=[]),dict(pool=['same','same']),dict(pool=['bad id']),dict(areas={'Landing':True}),
            dict(areas={'Unknown':False}),dict(areas={'Gallery':1}),dict(routes=[['Landing','Sump',45]]),
            dict(routes=[['Landing','Ridge',-1]]),dict(routes=[['Landing','Ridge',1]]*2),
            dict(routes=[['Landing','Ridge',2.5]]),dict(unknown=2)]):
        data['treedaleExpedition']=dict(cfg,**patch)
        src.write_text(json.dumps(data))
        bad = root/f'bad{n}.sqlite'
        run('init',bad,src,fail=True)
        run('init',bad,fixture)
    # A campaign can start on the road outside the actual supply base.
    data['treedaleExpedition']=dict(cfg,base='Gallery')
    src.write_text(json.dumps(data))
    save=root/'base.sqlite'
    start(src)
    assert report()['base']=='Gallery'
    act('visit','move','Ridge')
    act('return','move','Landing')
    act('road','resupply',fail=True)
    act('out','move','Ridge')
    act('base','move','Gallery')
    assert report()['visit']==1
    act('restocked','resupply')
    assert report()['visit']==2
    # Regional travel can have non-default times without any encounter rules.
    route = ['Landing','Ridge',930]
    for i,policy in enumerate([dict(routes=[]),dict(routes=[route],die=6),
                               dict(routes=[route,route]),dict(routes=[['Landing','Sump',5]]),
                               dict(routes=[['Landing','Ridge',True]])]):
        data['treedaleExpedition']=policy
        src.write_text(json.dumps(data))
        run('init',root/f'invalid-route{i}.sqlite',src,fail=True)
    data['treedaleExpedition']=dict(routes=[route])
    src.write_text(json.dumps(data))
    save=root/'routes.sqlite'
    start(src)
    src.unlink()
    assert act('out','move','Ridge')['elapsed']==930
    assert act('back','move','Landing')['elapsed']==60
    act('no-visit','resupply',fail=True)
    run('dm',save,'expedition',fail=True)
    # Upgrade a pre-expedition save without opting it into any new policy.
    save = root/'old.sqlite'
    start(fixture.with_name('independent.odm.workshop'))
    with sqlite3.connect(save) as db:
        db.executescript('DROP TABLE expedition_check; DROP TABLE expedition_pool;'
                         'DROP TABLE expedition_area; DROP TABLE route_time;'
                         'DROP TABLE expedition; PRAGMA user_version=73;')
    run('dm',save,'expedition',fail=True)
    run('look',save)
    assert act('old-road','move','North Track')['elapsed']==60
    run('dm',save,'expedition',fail=True)
    with sqlite3.connect(save) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(81,)
        assert not db.execute('PRAGMA foreign_key_check').fetchall()
    print('Expedition clocks, private checks, finite draws, resupply, route timing and rollback passed.')
