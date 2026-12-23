"""M1. Exercise independent workshop starts through separate CLI processes."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, digest, BUNDLE
from willowbank import play, start


def doc(place="Test Haven", road="Test Road"):
    return dict(kind="odm.workshop",version=1,manifest=dict(name="Independent trial"),
                locations=[dict(name=place, connections=[road]),dict(name=road, connections=[place])],
                treedaleStart=dict(location=place,seconds=86370,copper=37,items={"Torch":2,"Dagger":1}))


def setup(folder, data, level='1'):
    folder.mkdir()
    source = folder/'workshop.json'
    source.write_text(json.dumps(data))
    save = folder/'trial.sqlite'
    run('init',save,source)
    run('actor-add',save,'worker','Guest',level,'14','14','12','10','10','12')
    return save


def dm(save,*args):
    return json.loads(run('dm',save,*args))


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    save = setup(root/'ordinary',doc())
    assert 'Test Haven' in play(save,'begin','start')
    assert 'replayed' in play(save,'begin','start')
    opening = dm(save,'resume')
    assert opening['time']=='23:59:30' and opening['self']['cp']==37
    assert {v[1]:v[2] for v in opening['inventory']['items']}=={'Torch':2,'Dagger':1}
    assert not opening['work']
    assert 'granary' not in run('look',save).lower()
    move = ('act','depart','worker','move','Test Road')
    receipt = dm(save,*move)
    assert receipt == dm(save,'receipt','depart') == dm(save,*move)
    assert receipt['day']==2 and receipt['time']=='00:00:30'
    assert dm(save,'checkpoint')['surroundings']['location']=='Test Road'
    play(save,'home','move','Test Haven')
    assert dm(save,'resume')['surroundings']['location']=='Test Haven'
    before = digest(save)
    play(save,'repeat','start',fail=True)
    play(save,'lost','move','Willowbank',fail=True)
    assert before==digest(save)

    # Same titles as the legacy workshop must not inject a cart, shops or jobs.
    data = doc('Willowbank','South Road')
    data['npcs']=[dict(name='Len Alder')]
    data['treedaleStart'].update(seconds=0,copper=0,items={})
    other = setup(root/'names',data)
    assert 'Mara' not in play(other,'begin','start')
    with sqlite3.connect(other) as db:
        for table in ('festival_cart','npc_combatant','market_vendor','inventory','delivery_job'):
            assert not db.execute('SELECT count(*) FROM '+table).fetchone()[0],table
        assert db.execute("SELECT count(*) FROM world_record WHERE kind='location'").fetchone()==(2,)
    for action in ('accept','inspect','report','load-cart'):
        play(other,'bad',action,fail=True)
    assert 'granary' not in run('look',other).lower()
    assert dm(other,'resume')['self']['cp']==0

    data = doc()
    del data['treedaleStart']['items']
    other = setup(root/'profile',data,'3')
    play(other,'start','start','dao-v13')
    assert dm(other,'resume')['slots2']==2
    assert 'Leather' in run('inventory',other)

    run('npc-add',other,'opponent','Sentry','Test Haven','guard')
    play(other,'engage','fight','opponent','--dice','20','1')
    assert dm(other,'checkpoint')['self']['combat']
    play(other,'beam','cast','eldritch-blast opponent','--dice','20','20','6','6')
    assert not dm(other,'resume')['self']['combat']

    # Workshop cash wins over an actor pack. Omitted items inherit the pack.
    build = Path(__file__).resolve().parents[1]/'data'/'rogue.json'
    for replace in (False, True):
        if replace:
            data['treedaleStart']['items']={'Torch':1}
        other = setup(root/f'kit{replace}',data)
        run('actor-build',other,'visitor',build)
        run('play',other,'begin','visitor','start')
        view = dm(other,'resume')
        assert view['self']['cp']==37
        actual = {v[1]:v[2] for v in view['inventory']['items']}
        assert actual==({'Torch':1} if replace else json.loads(build.read_text())['inventory'])

    for n,patch in enumerate([None,[],{},dict(location='missing'),dict(seconds=86400),
            dict(seconds=-1),dict(copper=True),dict(copper=2**40),dict(items=[]),
            dict(items={'Torch':0}),dict(items={'Torch':1,'torch':2}),dict(extra=1),
            dict(location='Test Haven\0junk'),dict(items={' ':1})]):
        data = doc()
        if not patch:
            data['treedaleStart']=patch
        else:
            data['treedaleStart'].update(patch)
        source=root/'invalid.json'
        source.write_text(json.dumps(data))
        bad=root/f'invalid{n}.sqlite'
        run('init',bad,source,fail=True)
        run('init',bad,BUNDLE)
    data = doc()
    data['locations'].append(dict(name='test haven'))
    source.write_text(json.dumps(data))
    run('init',root/'ambiguous.sqlite',source,fail=True)
    data = doc()
    data['locations'][0]['visibility']='dm'
    source.write_text(json.dumps(data))
    run('init',root/'private.sqlite',source,fail=True)
    data = doc()
    data['locations'][0]['ref']='x'*128
    source.write_text(json.dumps(data))
    run('init',root/'overflow.sqlite',source,fail=True)

    # The save must be self-contained once the source workshop disappears.
    source = Path(__file__).resolve().parents[1]/'fixtures'/'independent.odm.workshop'
    other = setup(root/'example',json.loads(source.read_text()))
    (other.parent/'workshop.json').unlink()
    opened = dm(other,'act','open','worker','start')
    assert opened==dm(other,'receipt','open')
    assert opened['location']=='Haven' and opened['work']==[]
    private = root/'notes.json'
    private.write_text(json.dumps(dict(facts=[
        dict(key='plan',kind='knowledge',value='Return to Haven',audience=['player']),
        dict(key='private',kind='knowledge',value='GM only',audience=['gm'])])))
    dm(other,'remember','notes',private)
    dm(other,'act','out','worker','move','North Track')
    recovered = dm(other,'checkpoint')
    assert recovered==dm(other,'resume') and recovered['day']==2
    assert recovered['surroundings']['knowledge']=={'plan':'Return to Haven'}
    assert 'GM only' in str(dm(other,'facts','gm'))
    dm(other,'act','back','worker','move','Haven')
    assert dm(other,'resume')['surroundings']['location']=='Haven'

    legacy = root/'legacy.sqlite'
    start(legacy)
    assert 'granary job available' in run('look',legacy)
print('Independent starts, legacy isolation, equipment, travel and recovery passed')
