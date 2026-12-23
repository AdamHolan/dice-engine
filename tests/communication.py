"""Selective scouting reports, range checks, and one-turn sensory snapshots."""
import json
import sqlite3
from pathlib import Path
import tempfile
from smoke import run, BUNDLE, digest
from scenes import MILL, WASH
from willowbank import play
from spell_slots import look
from healing import spell_result
from clouds import position

imp = 'npc:chain-spirit'
ally = 'npc:scout'


def setup(name, draft, destination):
    s = root / (name+'.sqlite')
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial','3','18','14','14','8','12','18','deception')
    play(s,'start','start','dao-v9')
    play(s,'summon','ritual','find-familiar')
    run('scene-prepare',s,draft)
    play(s,'travel','move',destination)
    run('npc-add',s,'scout','Scout',destination,'guard')
    run('npc-side',s,'scout','party')
    return s


def dm(*args,fail=False):
    before=digest(s)
    response=run('dm',s,*args,fail=fail)
    if fail or args[0] in ('observe','survey','facts','resume','journal','receipt'):
        assert digest(s)==before
    if not fail:
        return json.loads(response)


with tempfile.TemporaryDirectory() as folder:
    root=Path(folder)
    s=setup('scaled',MILL,'South Road')
    play(s,'clear','shift-prop','timber 9,5','--dice','18')
    for i,actor in enumerate((imp,ally)):
        play(s,'go'+str(i),'scout',actor+' side-channel')
    before=dm('resume')
    survey=dm('survey',imp)
    assert survey==dm('survey',ally)
    assert survey['area']=='side-channel' and len(survey['visible'])==3, survey
    assert 'prop:lamp' in str(survey) and 'prop:lamp' not in str(dm('survey','player'))
    dm('sight','bad',imp,'prop:timber',fail=True)
    dm('sight','bad','player','prop:lamp',fail=True)
    dm('sight','lamp',imp,'prop:lamp')
    dm('sight','lines',imp,'prop:gauge')
    dm('sight','seen',ally,'prop:gauge')
    assert before==dm('resume') and not dm('facts')
    dm('report','far',imp,'lamp',fail=True)
    dm('report','far',ally,'seen',fail=True)
    dm('relay','bad',ally,'seen',fail=True)
    dm('relay','bad',imp,'seen',fail=True)
    play(s,'obstruct','shift-prop','timber 9,4','--dice','18')
    assert 'covered-walk' not in dm('observe',imp)['routes']
    relay=('relay','first',imp,'lamp')
    assert dm(*relay)==dm(*relay)==dm('receipt','first')
    dm('report','first',imp,'lamp',fail=True)
    dm('relay','first',imp,'lines',fail=True)
    assert len(dm('facts'))==1
    reported=dm('facts')[0]['value']['reported']
    assert dm('resume')['lastSight']=={'reported':reported}
    assert dm('facts','gm')[-1]['fact']['evidence']['channel']=='telepathy'
    assert reported['visible']==[{'name':'Oil lamp','lit':1}],reported
    assert 'prop:' not in str(reported)
    before=look(s)
    see=('act','eyes','worker','share-senses')
    with sqlite3.connect(s) as db:
        db.execute("CREATE TRIGGER stop BEFORE INSERT ON dm_receipt BEGIN SELECT RAISE(ABORT,'blocked'); END")
    dm(*see,fail=True)
    assert look(s)==before
    with sqlite3.connect(s) as db:
        db.execute('DROP TRIGGER stop')
    result=dm(*see)
    assert result==dm(*see)==dm('receipt','eyes')
    assert dm('resume')['lastAction']=='share-senses'
    assert result['elapsed']==6 and len(result['sharedSight']['visible'])==3,result
    assert 'prop:' not in str(result) and 'timber' not in str(result)
    assert look(s)['seconds']==before['seconds']+6
    assert dm('observe','player')['area']=='covered-walk'
    play(s,'reopen','shift-prop','timber 9,5','--dice','18')
    play(s,'join','approach','side-channel')
    dm('report','spoke',ally,'seen')
    play(s,'water','open-water','sluice')
    assert 'prop:gauge' not in str(dm('survey',imp))
    dm('sight','dark',imp,'prop:gauge',fail=True)
    assert result==dm(*see)
    current=dm('act','again','worker','share-senses')['sharedSight']
    assert {'name':'Oil lamp','lit':0,'wet':1} in current['visible'],current
    assert dm('facts')[0]['value']['reported']==reported
    play(s,'inside','enter-vessel')
    dm('relay','inside-fail',imp,'lines',fail=True)
    dm('act','inside-fail','worker','share-senses',fail=True)
    play(s,'outside','exit-vessel')
    play(s,'hide','dismiss-familiar')
    dm('relay','absent',imp,'lines',fail=True)
    dm('act','absent','worker','share-senses',fail=True)
    play(s,'return','recall-familiar')
    dm('relay','past',imp,'lines')
    assert 'Waterline gauge' in str(dm('facts')[-1])

    play(s,'stay','order-familiar','stay')
    play(s,'walk','approach','covered-walk')
    play(s,'leave','move','Willowbank')
    dm('relay','remote',imp,'lines',fail=True)
    dm('act','remote','worker','share-senses',fail=True)
    play(s,'return-map','move','South Road')
    assert dm('resume')['lastSight'] is None
    assert len(dm('facts'))==3

    s=setup('abstract',WASH,'Willowbank Cookhouse')
    dm('sight','candle',imp,'prop:candle')
    dm('relay','unscaled',imp,'candle',fail=True)
    dm('act','unscaled','worker','share-senses',fail=True)
    dm('report','here',imp,'candle')
    assert 'Candle' in str(dm('facts'))
    print('Exploration reports, live sight, replay, darkness, dismissal, unscaled and vessel limits passed')

    s=setup('battle',MILL,'South Road')
    run('npc-add',s,'watch','Watch','South Road','guard')
    spell_result(s,'fight','fight','watch,chain-spirit,scout',15,1,20,5)
    position(s,'watch',8,4)
    position(s,'chain-spirit',7,4)
    position(s,'scout',7,5)
    dm('survey',imp,fail=True)
    dm('sight','watcher',imp,'8,4')
    dm('sight','guard',ally,'8,4')
    dm('report','far',imp,'watcher',fail=True)
    dm('relay','fake',ally,'guard',fail=True)
    dm('relay','borrow',imp,'guard',fail=True)
    position(s,'watch',9,4)
    dm('relay','mind',imp,'watcher')
    assert dm('resume')['lastSight']['reported']['visible'][0]['at']==[8,4]
    assert len(dm('facts'))==1
    play(s,'done','npc-turn')
    dm('act','combat','worker','share-senses',fail=True)
    print('Combat bond, source filtering, historical position and action limits passed')
