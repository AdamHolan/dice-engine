"""Build a disposable two-grant variant against the unmodified native library."""
from pathlib import Path
import json
import shlex
import subprocess
import sys
import tempfile

build=Path(sys.argv[1]).resolve()
sys.path.insert(0,'tools')
from caster_profiles import compile_profiles

with tempfile.TemporaryDirectory() as directory:
    tmp=Path(directory)
    profile=json.loads(Path('data/caster-profiles.json').read_text())[1]
    for bad in [{'class':'warlock','casting':'INT'}, {'class':'unknown'}, {'lineage':'unknown'}]:
        try:
            compile_profiles([dict(profile,**bad)])
        except ValueError:
            continue
        raise AssertionError(bad)
    profile['id']='alternate-v1'
    profile['known'].remove('hold-person')
    profile['grants'].append('hold-person')
    ward=json.loads(Path('data/caster-profiles.json').read_text())[3]
    ward['id']='plain-v1'
    ward['ward']=dict(hp_per_slot=3,cold_per_slot=0,seconds=120)
    for bad in [dict(seconds=0),dict(hp_per_slot=True),dict(cold_per_slot=-1)]:
        try:
            compile_profiles([dict(ward,ward={**ward['ward'],**bad})])
        except ValueError:
            continue
        raise AssertionError(bad)
    frost=dict(profile,id='frost-v1',wrath=dict(vessel='Crystal Flask',damage='cold'))
    for bad in [dict(damage='unknown'),dict(vessel=''),dict(vessel='bad|label')]:
        try:
            compile_profiles([dict(frost,wrath={**frost['wrath'],**bad})])
        except ValueError:
            continue
        raise AssertionError(bad)
    owl=dict(profile,id='owl-v1',familiar=dict(form='Owl',hp=1,ac=11,dex=1,walk=5))
    for bad in [dict(hp=0),dict(walk=7),dict(dex=True),dict(form='bad|label'),
                dict(darkvision_feet=7),dict(darkvision_feet=True),dict(devils_sight=True),
                dict(devils_sight=1,darkvision_feet=60),dict(fly=7),dict(fly=True),dict(invisibility=1)]:
        try:
            compile_profiles([dict(owl,familiar={**owl['familiar'],**bad})])
        except ValueError:
            continue
        raise AssertionError(bad)
    owl['familiar']['darkvision_feet']=120
    talons=dict(to_hit=4,piercing_die=6,bonus=1,poison_d6=0,con_dc=0)
    for bad in [dict(con_dc=10),dict(poison_d6=1),dict(piercing_die=5),dict(to_hit=True)]:
        try:
            compile_profiles([dict(owl,familiar={**owl['familiar'],'chain_attack':{**talons,**bad}})])
        except ValueError:
            continue
        raise AssertionError(bad)
    owl['familiar']['chain_attack']=talons
    (tmp/'caster-profiles.inc').write_text(compile_profiles([profile,ward,frost,owl]))
    exe=tmp/'treedale'
    subprocess.run([*shlex.split(sys.argv[2]),'-Iinclude','-Ivendor','-I'+directory,'-I'+str(build),
                    '-std=c17','src/spell_slots.c',build/'main.o',build/'libtreedale.a',
                    '-o',exe,*shlex.split(sys.argv[3])],check=True)
    sys.argv[1]=str(exe)
    from smoke import run,BUNDLE
    from willowbank import play
    from healing import spell_result
    from spell_slots import look
    s=tmp/'owl.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'reader','Reader','3','8','14','14','8','12','18','deception')
    run('play',s,'arrive','reader','start','owl-v1')
    run('play',s,'call','reader','ritual','find-familiar')
    run('play',s,'hide','reader','dismiss-familiar')
    run('play',s,'return','reader','recall-familiar')
    assert look(s)['familiar']=='chain-spirit following 1/1' and 'Owl' in run('npc',s,'chain-spirit')
    from scenes import WASH
    run('scene-prepare',s,WASH)
    run('play',s,'travel','reader','move','Willowbank Cookhouse')
    run('play',s,'dark','reader','douse-prop','candle')
    assert 'prop:mark' in run('dm',s,'survey','npc:chain-spirit')
    assert 'prop:mark' not in run('dm',s,'survey','player')
    print('Alternate owner, vessel-independent familiar and custom darkvision passed')
    s=tmp/'talons.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','deception')
    play(s,'arrive','start','owl-v1')
    play(s,'call','ritual','find-familiar')
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    spell_result(s,'fight','fight','watch,chain-spirit',20,10,1)
    from clouds import position
    position(s,'chain-spirit',5,4)
    detail=spell_result(s,'attack','chain-attack','watch',18,6)['details']
    assert detail['melee']['damage']==7 and detail['chain']['poison']==0
    print('Alternate familiar reaction attack without poison passed')
    s=tmp/'grants.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','deception')
    play(s,'arrive','start','alternate-v1')
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    spell_result(s,'fight','fight','watch',20,1)
    spell_result(s,'hold','cast','hold-person watch',20)
    play(s,'finish','end-turn')
    assert look(s)['free_casts']=={'hex':1,'hold-person':0}
    spell_result(s,'enemy','enemy-melee','',1)
    spell_result(s,'curse','cast','hex dex watch')
    assert look(s)['free_casts']=={'hex':0,'hold-person':0}
    assert look(s)['spell_slots'][1]==2
    print('Independent grants on an alternate profile passed')
    s=tmp/'plain.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','deception')
    play(s,'arrive','start','plain-v1')
    play(s,'ward','cast','armor-of-agathys')
    assert look(s)['temporary_hp']==6 and look(s)['temporary_seconds']==120
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    spell_result(s,'fight','fight','watch',1,20)
    d=spell_result(s,'hit','enemy-melee','',18,3)['details']
    assert d['ward']==dict(temporaryHP=2,absorbed=4,hits=0,cold=0)
    print('Alternate temporary HP definition without retaliation passed')
    s=tmp/'frost.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','deception')
    play(s,'arrive','start','frost-v1')
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    run('npc-defense',s,'watch','cold','vulnerability')
    spell_result(s,'fight','fight','watch',19,1)
    d=spell_result(s,'hit','attack','wrath watch',19,4)['details']
    assert d['wrath']==dict(type='cold',raw=2,damage=4)
    print('Alternate carried vessel and typed damage passed')
