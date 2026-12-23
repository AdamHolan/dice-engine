"""Freeze social context once. Query personal knowledge from the live DM save."""
import json
from pathlib import Path
import re
import subprocess
import sys

SITES={1:'common supper',2:'second supper',3:'archive',4:'expedition',5:'lecture'}


class SocialSnapshot:
    def __init__(self):
        self.encounters=[]

    def observe(self,day,labels,peers):
        # Keep only this replay's directed eligible meetings, never mere co-presence.
        self.encounters.append((bytes(labels),tuple(peers)))

    def freeze(self,population,memory):
        self.population=population
        self.memory=memory

    def cards(self,seating):
        from preferences import TRAITS,DRIVES
        if len(self.encounters)!=seating['day']:
            raise ValueError('wrong snapshot day')
        roles=seating['roles']
        p,m=self.population,self.memory
        result={}
        for name,i in roles.items():
            def trait(k):
                return (p.data[i*(p.size//4)+14+k//8]>>(4*(k%8)))&15
            ties={}
            for peer,j in roles.items():
                if i==j:
                    continue
                meetings=[[day,SITES[labels[i]]] for day,(labels,peers)
                          in enumerate(self.encounters,1) if peers[i]==j]
                if meetings:
                    ties[peer]=dict(strength=m.score[i].get(j,0),lasting=j in m.known[i],
                                    count=len(meetings),recent=meetings[-4:])
            preferred=m.best[i]
            result[name]=dict(resident=i,
                temperament=dict(zip(TRAITS,map(trait,(12,1,13,14)))),
                values=dict(zip(DRIVES,map(trait,range(8,12)))),
                preferred=next((k for k,v in roles.items() if v==preferred),
                               preferred if preferred>=0 else None),ties=ties)
        return dict(version=1,seating=seating,cards=result)


def query(engine,branch,name,key=None):
    seating=json.loads((branch/'seating.json').read_text())
    data=json.loads((branch/'profiles.json').read_text())
    if data['version']!=1 or data['seating']!=seating:
        raise ValueError('profile snapshot mismatch')
    if not re.fullmatch('[a-z][a-z0-9_-]*',name) or name not in seating['roles']:
        raise ValueError('unknown role')
    card=data['cards'][name]
    if card['resident']!=seating['roles'][name]:
        raise ValueError('resident mismatch')
    # Let the engine apply audience, replacement and retirement semantics.
    facts=json.loads(subprocess.check_output(
        [engine,'dm',branch/'trial.sqlite','facts','npc:'+name],stderr=subprocess.PIPE))
    known={f['key']:f['value'] for f in facts}
    if key is not None:
        if key not in known:
            raise ValueError('unknown personal fact')
        return {key:known[key]}
    opening=known.pop(name,None)
    concern=known.pop('concern_'+name,None)
    recent=list(known)[-3:]
    # Leave long statements available by key without clipping quotations.
    def brief(value):
        return value if len(json.dumps(value,ensure_ascii=False))<=320 else {'fetchByKey':True}
    return dict(role=name,simulationDay=seating['day'],**card,
                openingBelief=brief(opening),concern=brief(concern),earlierKeys=list(known)[:-3][-8:],
                omitted=max(0,len(known)-11),
                recentFacts={k:brief(known[k]) for k in recent})


if __name__=='__main__':
    base=Path(__file__).resolve().parents[1]
    try:
        if len(sys.argv) not in (2,3):
            raise ValueError('expected role and optional fact key')
        card=query(base/'build/treedale',base/'build/branch',*sys.argv[1:])
        print(json.dumps(card,separators=(',',':'),ensure_ascii=False))
    except (KeyError,TypeError,ValueError,OSError,subprocess.CalledProcessError):
        sys.exit('NPC or personal fact unavailable')
