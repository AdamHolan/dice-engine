"""Versioned loadout, slot recovery and opt-in per-strike movement."""
from pathlib import Path
import tempfile
from smoke import run,BUNDLE
from willowbank import play
from hazards import add_mage
from healing import spell_result
from spell_slots import look

def start(save,level=3):
    run('init',save,BUNDLE)
    run('actor-add',save,'worker','Trial',str(level),'8','14','14','8','12','18','deception')
    play(save,'start','start','dao-v1',fail=level!=3)

with tempfile.TemporaryDirectory() as folder:
    root=Path(folder)
    start(root/'wrong.sqlite',2)
    s=root/'test.sqlite'
    start(s)
    v=look(s)
    assert v['hp']==24 and v['spell_slots']==[0,2]+[0]*7
    assert v['known_spells']=='eldritch-blast, hold-person, spike-growth'
    play(s,'bad','unprepare-spell','hold-person',fail=True)
    add_mage(s,9)
    play(s,'wrong','cast','web 11,4',fail=True)
    spell_result(s,'thorns','cast','spike-growth 11,4')
    spell_result(s,'hold','enemy-turn','')
    def blast():
        return spell_result(s,'blast','cast','eldritch-blast push10 mage',19,10,1,2,3,4)
    result=blast()
    assert result['details']==blast()['details']
    d=result['details']
    hit,=d['spell_attacks']['attacks']
    assert hit['total']==25 and hit['damage']==14
    assert d['forced_moves'][0]['to']==[11,4]
    assert [e['damage'] for e in d['hazard_events']]==[3,7]
    assert look(s)['spell_slots'][1]==1
    print('Pact blast passed')
    spell_result(s,'wait','enemy-turn','')
    play(s,'escape','withdraw','Willowbank Granary')
    assert '3/3 d8' in run('look',s)
    play(s,'rest','short-rest','1','--dice','8')
    assert look(s)['spell_slots'][1]==2
    assert 'replayed' in play(s,'rest','short-rest','1','--dice','8')
    for choice,dice,feet in [('push5 ',[19,5],5),('push10 ',[1],0),('',[20,5,5],0)]:
        s=root/(str(dice[0])+'.sqlite')
        start(s)
        add_mage(s,9)
        d=spell_result(s,'hit','cast','eldritch-blast '+choice+'mage',*dice)['details']
        assert sum(m['moved_feet'] for m in d.get('forced_moves',[]))==feet
        if not choice:
            assert d['spell_attacks']['attacks'][0]['damage']==14
    print('Pact rest, misses, opt-in movement and critical damage passed')

    # The chat path must expose the same movement without sharing internal IDs.
    import json
    s=root/'dm.sqlite'
    start(s)
    add_mage(s,9)
    cmd=('dm',s,'act','push','worker','cast','eldritch-blast push5 mage','--dice','19','4')
    receipt=json.loads(run(*cmd))
    assert receipt==json.loads(run(*cmd))
    assert any(f['at']==[10,4] for f in receipt['visible'])
    assert receipt['effects'][0]['hpDelta']==-8
    print('DM projection and retry passed')

    import sys
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
    from caster_profiles import compile_profiles
    base=json.loads((Path(__file__).resolve().parents[1]/'data/caster-profiles.json').read_text())[0]
    other=dict(base,id='alternate-v1',recovery='long',slots=1,casting='INT')
    assert 'TD_INT' in compile_profiles([base,other])
    for bad in [base,dict(other,slots=4),dict(other,known=['unknown']),
                dict(other,strike=dict(other['strike'],push_feet=15))]:
        try:
            compile_profiles([base,bad])
        except ValueError:
            continue
        raise AssertionError(bad)
    print('Profile validation passed')
