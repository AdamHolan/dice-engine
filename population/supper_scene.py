"""Freeze one C9 seating into an isolated native Willowbank playtest."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from attendance import Supper
from npc import SocialSnapshot
from venue import ROOT,run

BASE=ROOT.parent
PREP=BASE/'build'

class Seating(Supper):
    def observe(self,day,towns,labels,peers):
        self.snapshot.observe(day,labels,peers)
        guests=[i for i,t in enumerate(towns) if t==0 and labels[i]==1]
        pairs=[(i,peers[i]) for i in guests if i<peers[i] and peers[peers[i]]==i]
        if day==119:
            self.prior=pairs
        if day==120:
            self.guests=guests
            self.pairs=pairs
        super().observe(day,towns,labels,peers)

def draft(build):
    model=Seating(1020,60)
    model.snapshot=SocialSnapshot()
    run(build,days=120,attendance=model,freeze=model.snapshot.freeze)
    # Yesterday's two diners are both here again. Only one has a new tablemate.
    partners={i:j for pair in model.pairs for i,j in (pair,pair[::-1])}
    a,b=next((i,j) for pair in model.prior for i,j in (pair,pair[::-1])
             if i in model.guests and i not in partners and j in partners)
    seating=dict(revision=1,day=120,town=0,site=1,guests=model.guests,
                yesterday=list(map(list,model.prior)),today=list(map(list,model.pairs)),roles=dict(nell=a,orin=b,fen=partners[b]))

    return model.snapshot.cards(seating)

def backfill(build,folder):
    data=draft(build)
    if data['seating']!=json.loads((folder/'seating.json').read_text()):
        raise ValueError('replay differs from pinned seating')
    with (folder/'profiles.json').open('x') as f:
        json.dump(data,f,indent=2)

def create(build,folder,*,test=False):
    data=draft(build)
    seating=data["seating"]
    folder.mkdir()
    save=folder/'trial.sqlite'
    def call(op,*args,doc=None):
        return subprocess.run([build/'treedale',op,save,*args],check=True,capture_output=True,
                              text=True,input=json.dumps(doc) if doc else None).stdout
    try:
        (folder/'profiles.json').write_text(json.dumps(data,indent=2))
        (folder/'seating.json').write_text(json.dumps(seating,indent=2)+'\n')
        call('init',BASE/'fixtures/village.odm.workshop')
        call('actor-add','reed','Ilyan Reed','1','8','14','14','16','12','10','perception')
        call('scene-prepare',BASE/'fixtures/supper.json')
        call('play','arrival','reed','start')
        call('play','supper','reed','move','Willowbank Cookhouse')
        facts=[]
        def fact(key,value,who):
            facts.append(dict(key=key,value=value,kind='knowledge',audience=[who]))
        fact('seating',seating,'gm')
        fact('exchange','Nell and Orin accidentally swapped bundles here yesterday. The patterns remain in the unopened parcel on Orin’s lap.','gm')
        fact('nell','I sat beside a man with a chipped front tooth last night. We hung our bundles on the same peg. Father wraps his wooden shoe patterns in linen stitched with red triangles. I have not opened this one.','npc:nell')
        fact('orin','I shared supper yesterday with a girl in a blue apron. My green-hemmed bundle holds a copper printing plate of two swifts. I snagged the hem on the peg. I brought it back unopened to deliver after supper.','npc:orin')
        fact('fen','I sat down with Orin just now. He asked me to mind the parcel on his lap if he went for seconds. I do not know what is in it.','npc:fen')
        call('dm','remember','opening','-',doc=dict(facts=facts))
        view=json.loads(call('dm','resume'))
        assert view['surroundings']['scene']=='supper-parcels',view
        assert 'swifts' not in str(view)
        if test:
            call('dm','act','walk','reed','approach','benches')
            assert json.loads(call('dm','resume'))['surroundings']['area']=='benches'
            assert 'swifts' in call('dm','facts','npc:orin')
            assert 'swifts' not in call('dm','facts','npc:fen')+call('dm','facts','player')
        (folder/'ready').touch()
    except subprocess.CalledProcessError as exc:
        raise RuntimeError(exc.stderr) from exc

if __name__=='__main__':
    build=Path(sys.argv[1]).resolve()
    if sys.argv[2:]==['--profiles']:
        backfill(build,PREP/'branch')
    elif sys.argv[2:]==['--prepare']:
        create(build,PREP/'branch')
    else:
        with tempfile.TemporaryDirectory() as tmp:
            create(build,Path(tmp)/'branch',test=True)
        print('Supper scene passed')
