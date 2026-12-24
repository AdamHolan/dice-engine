"""Long-rest grants, targeted damage and independent slot recovery."""
import json
import sqlite3
import tempfile
from pathlib import Path
from smoke import run,BUNDLE
from willowbank import play
from hazards import add_mage
from healing import spell_result
from spell_slots import look
from scorching_ray import setup_targets

def start(s):
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','8','14','14','8','12','18','deception')
    play(s,'arrive','start','dao-v2')

def cast(s,k,target,*faces):
    return spell_result(s,k,'cast',target,*faces)['details']

def dm(s,*args):
    return json.loads(run('dm',s,*args))

with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    s=root/'spell.sqlite'
    start(s)
    add_mage(s,9)
    play(s,'bad','cast','hex dex missing',fail=True)
    h=cast(s,'hex','hex dex mage')
    assert h['grant_payment']=='grant' and h==cast(s,'hex','hex dex mage')
    assert look(s)['concentration']=='Hex' and look(s)['spell_slots'][1]==2
    play(s,'again','cast','hex str mage',fail=True)
    play(s,'levelled','cast','spike-growth 11,4',fail=True)
    play(s,'rollback','cast','eldritch-blast mage','--dice','19','10',fail=True)
    d=cast(s,'hit','eldritch-blast push5 mage',19,10,6)
    assert d['mark_damage']==dict(raw=6,necrotic=6)
    assert d['spell_attacks']['attacks'][0]['damage']==20
    assert d['forced_moves'][0]['moved_feet']==5
    spell_result(s,'hold','enemy-turn','')
    play(s,'early','cast','hex-move mage',fail=True)
    assert cast(s,'again','hex str mage')['grant_payment']=='slot'
    assert look(s)['spell_slots'][1]==1
    play(s,'escape','withdraw','Willowbank Granary')
    play(s,'rest','short-rest')
    assert look(s)['spell_slots'][1]==2 and not look(s)['concentration']
    with sqlite3.connect(s) as db:
        assert db.execute('SELECT spent,marked FROM spell_grants').fetchone()==(1,'')
    play(s,'long','long-rest')
    with sqlite3.connect(s) as db:
        assert db.execute('SELECT spent FROM spell_grants').fetchone()==(0,)

    s=root/'weapon.sqlite'
    start(s)
    add_mage(s,9)
    run('npc-defense',s,'mage','necrotic','resistance')
    assert cast(s,'hex','hex@2 wis mage')['grant_payment']=='slot'
    d=spell_result(s,'arrow','shoot','mage',20,3,3,3,4)['details']
    assert d['mark_damage']==dict(raw=7,necrotic=3)
    spell_result(s,'hold','enemy-turn','')
    assert cast(s,'free','hex int mage')['grant_payment']=='grant'
    assert 'mark_damage' not in cast(s,'miss','eldritch-blast mage',1)
    spell_result(s,'next','enemy-turn','')
    cast(s,'replace','spike-growth 11,4')
    assert look(s)['concentration']=='Spike Growth'
    spell_result(s,'wait','enemy-turn','')
    assert 'mark_damage' not in cast(s,'plain','eldritch-blast mage',19,1)

    s=root/'targets.sqlite'
    start(s)
    setup_targets(s,['oak','pine'],hp=12)
    cast(s,'hex','hex wis oak')
    assert 'mark_damage' not in cast(s,'other','eldritch-blast pine',19,1)
    for key in ('one','two'):
        spell_result(s,key,'enemy-turn','')
    cast(s,'finish','eldritch-blast oak',19,10,1)
    spell_result(s,'three','enemy-turn','')
    assert cast(s,'move','hex-move pine')['grant_payment']=='transfer'
    assert look(s)['spell_slots'][1]==2
    assert cast(s,'moved','eldritch-blast pine',19,1,2)['mark_damage']['raw']==2
    print('Hex, spell grants and attack riders passed')

    s=root/'chat.sqlite'
    start(s)
    assert dm(s,'resume')['freeCasts']=={'hex':1}
    run('npc-add',s,'watch','Guard','Willowbank','guard')
    spell_result(s,'fight','fight','watch',20,1)
    cmd=('act','mark','worker','cast','hex dex watch')
    receipt=dm(s,*cmd)
    assert receipt['grantPayment']=='grant' and receipt==dm(s,*cmd)
    view=dm(s,'look','self')
    assert view['freeCasts']=={'hex':0} and view['slots2']==2
    assert view['hex']==dict(ability='dex',seconds=3600,transfer=0,visibleTarget='Guard'),view
    d=spell_result(s,'push','shove','watch',15,18,2)
    assert d['details']['shove']['won']
    play(s,'stop','end-concentration')
    assert 'hex' not in dm(s,'resume')

    s=root/'upgrade.sqlite'
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Old','3','8','14','14','8','12','18','deception')
    play(s,'arrive','start','dao-v1')
    before=look(s)
    with sqlite3.connect(s) as db:
        db.executescript('DROP TABLE spell_grants; PRAGMA user_version=60;')
    assert look(s)==before
    assert len(list(root.glob('upgrade.sqlite.v60-backup.*')))==1
    with sqlite3.connect(s) as db:
        assert db.execute('PRAGMA user_version').fetchone()==(82,)
    print('Hex DM, opposed checks and upgrade passed')
