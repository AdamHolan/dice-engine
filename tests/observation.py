"""Per-observer geometry, private evidence and selective historical reporting."""
import json
from pathlib import Path
import sqlite3
import subprocess
import tempfile

from clouds import position
from healing import spell_result
from smoke import BIN, BUNDLE, digest, run
from terrain import place
from willowbank import play

imp = 'npc:chain-spirit'


def setup(name, invisible=False):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3','8','14','14','8','12','18','deception')
    play(s, 'start', 'start', 'dao-v9')
    play(s, 'summon', 'ritual', 'find-familiar')
    if invisible:
        play(s, 'veil', 'cast', 'invisibility')
    run('npc-add',s,'watch','SecretIdentity','Willowbank','guard')
    run('npc-add',s,'scout','Scout','Willowbank','guard')
    run('npc-side',s,'scout','party')
    spell_result(s,'fight','fight','watch,chain-spirit,scout',15,1,20,5)
    return s


def dm(*args, fail=False):
    before = digest(save)
    result = run('dm',save,*args,fail=fail)
    if fail or args[0] not in ('sight','report'):
        assert before == digest(save)
    if fail:
        assert 'SecretIdentity' not in result and 'worker' not in result
        return
    return json.loads(result)


def visible(who):
    value = dm('observe',who)
    for hidden in ('worker','SecretIdentity','chain-spirit','watch','hp','initiative'):
        assert hidden not in json.dumps(value)
    return [row['at'] for row in value['visible']]


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    save = setup('wall')
    position(save,'watch',8,4)
    position(save,'chain-spirit',7,4)
    position(save,'scout',7,5)
    place(save,5,4,'wall')
    assert [8,4] not in visible('player')
    assert [8,4] in visible(imp) and [3,4] not in visible(imp)
    assert [7,4] in visible('npc:watch')
    dm('observe','npc:missing',fail=True)
    dm('observe','gm',fail=True)
    dm('sight','fail','player','8,4',fail=True)
    dm('sight','fail',imp,'7,4',fail=True)
    dm('sight','fail',imp,'6,4',fail=True)
    dm('sight','fight',imp,'8,4',fail=True)
    cmd = ('sight','s1',imp,'8,4')
    receipt = dm(*cmd)
    assert receipt == dm('receipt','s1') == dm(*cmd)
    assert set(receipt)=={'id','action','elapsed'}
    dm('sight','s1',imp,'7,5',fail=True)
    dm('sight','s2',imp,'7,5')
    assert len(dm('facts',imp))==2
    assert dm('facts','player')==dm('facts','npc:scout')==dm('journal')==[]
    assert 's1' not in str(dm('resume'))
    first = dm('facts',imp)[0]['value']
    assert first['visible']==[{'at':[8,4],'appearance':'creature'}]
    assert first['place']=='Willowbank' and first['round']==1
    evidence = dm('facts','gm')[0]['fact']
    assert evidence['evidence']['subject']=='npc:watch'
    fake = dict(evidence,key='fake')
    p = subprocess.run([BIN,'dm',save,'remember','fake','-'],input=json.dumps({'facts':[fake]}),
                       capture_output=True,text=True)
    assert p.returncode and not p.stdout
    report = ('report','r1',imp,'s1')
    dm(*report,fail=True)
    position(save,'watch',10,4)
    position(save,'chain-spirit',4,4)
    position(save,'scout',3,5)
    assert [8,4] not in visible(imp)
    assert dm(*cmd)==receipt
    dm('report','stolen','npc:scout','s1',fail=True)
    with sqlite3.connect(save) as db:
        db.execute("CREATE TRIGGER stop BEFORE INSERT ON dm_receipt BEGIN SELECT RAISE(ABORT,'blocked'); END")
    dm(*report,fail=True)
    assert not dm('facts')
    with sqlite3.connect(save) as db:
        db.execute('DROP TRIGGER stop')
    assert dm(*report)==dm('receipt','r1')
    assert dm('facts')[0]['value']=={'reported':first}
    assert dm('resume')['lastSight']=={'reported':first}
    assert len(dm('journal'))==1 and 'npc:watch' not in str(dm('journal'))
    dm('report','r1',imp,'s2',fail=True)
    dm('report','relay',imp,'r1',fail=True)
    dm('sight','scout-sees','npc:scout','3,4')
    dm('report','r2','npc:scout','scout-sees')
    assert len(dm('facts'))==2 and len(dm('facts',imp))==2
    position(save,'chain-spirit',7,4)
    assert dm(*report)==dm('receipt','r1')
    assert len(dm('journal'))==2

    save = setup('walk')
    before = dm('resume')
    capture = ('sight','east',imp,'4,4')
    original = dm(*capture)
    assert before == dm('resume')
    play(save,'approach','familiar-step','4,3')
    share = ('report','told',imp,'east')
    told = dm(*share)
    assert dm('facts')[0]['value']['reported']['from']==[5,3]
    assert dm('observe',imp)['from']==[4,3]
    play(save,'finish','npc-turn')
    play(save,'leave','withdraw','Willowbank Granary')
    assert 'lastSight' not in dm('resume')
    dm('observe',imp,fail=True)
    dm('sight','late',imp,'4,4',fail=True)
    dm('report','late',imp,'east',fail=True)
    assert dm(*capture)==original and dm(*share)==told
    assert len(dm('journal'))==1 and len(dm('facts',imp))==1
    play(save,'hide','dismiss-familiar')
    assert dm('facts',imp)[0]['value']['from']==[5,3]
    assert dm('facts')[0]['value']['reported']['place']=='Willowbank'

    spell_result(save,'new-fight','fight','granary-rat',18,2)
    assert dm('resume')['lastSight'] is None
    assert dm('facts')[0]['value']['reported']['from']==[5,3]
    dm('observe',imp,fail=True)

    save = setup('invisible',True)
    assert [3,4] not in visible('npc:watch') and [3,4] not in visible(imp)
    assert [4,4] in visible('player')
    dm('sight','hidden','npc:watch','3,4',fail=True)
    dm('sight','mine','player','4,4')
    assert dm('facts')[0]['value']['visible'][0]['at']==[4,4]
    assert not dm('facts',imp)
    print('Observer sight, walls, invisibility, selective reports, privacy and replay passed')
