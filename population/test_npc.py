"""Check pinned seating, live knowledge and corrections on an isolated copy."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path
from npc import query
from supper_scene import create,backfill

build=Path(sys.argv[1]).resolve()
engine=build/'treedale'
with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp)/'branch'
    create(build,folder)
    def read(name,*key):
        return query(engine,folder,name,*key)
    def rejected(*args):
        try:
            read(*args)
        except ValueError:
            return
        raise AssertionError(args)
    def remember(rid,value,prior=None):
        fact=dict(key='concern_orin',kind='knowledge',value=value,audience=['npc:orin'])
        if prior:
            fact['replaces']=prior
        subprocess.run([engine,'dm',folder/'trial.sqlite','remember',rid,'-'],check=True,
                       capture_output=True,input=json.dumps(dict(facts=[fact])),text=True)
    nell,orin,fen=map(read,['nell','orin','fen'])
    assert nell['preferred']=='orin' and orin['preferred']==26
    assert nell['temperament']['precision']==15 and orin['values']['belonging']==0
    assert fen['temperament']['risk_tolerance']==14 and 'nell' not in fen['ties']
    assert nell['ties']['orin']==dict(count=3,strength=2,lasting=False,
                                     recent=[[86,'lecture'],[114,'lecture'],[119,'common supper']])
    assert fen['ties']['orin']['recent']==[[120,'common supper']]
    rejected('gm')
    rejected('nell','exchange')
    remember('first','private')
    assert read('orin')['concern']=='private'
    rejected('fen','concern_orin')
    remember('second','changed','first')
    assert read('orin')['concern']=='changed'
    remember('third',None,'second')
    assert read('orin')['concern'] is None
    rejected('orin','concern_orin')
    path=folder/'seating.json'
    changed=json.loads(path.read_text())
    changed['roles']['orin']=9
    path.write_text(json.dumps(changed))
    rejected('orin')
    try:
        backfill(build,folder)
    except ValueError:
        pass
    else:
        raise AssertionError('mismatched replay')
print('NPC profile checks passed')
