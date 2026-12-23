"""Compile opt-in versioned loadouts. Only advertise exercised spell routes."""
import json
from pathlib import Path
import re
import sys

supported={'eldritch-blast':0,'hold-person':2,'spike-growth':2,'armor-of-agathys':2,'invisibility':2,'minor-illusion':0}
abilities={'STR','DEX','CON','INT','WIS','CHA'}

def compile_profiles(rows):
    seen=set()
    lines=[]
    if type(rows)!=list or not rows:
        raise ValueError('expected profiles')
    for p in rows:
        if set(p)-{'class','lineage','grants','ward','wrath','respite','familiar'}!=set('id level hit_die casting slot_level slots recovery known strike'.split()):
            raise ValueError('profile fields')
        name=p['id']
        if not re.fullmatch('[a-z][a-z0-9-]{0,24}-v[1-9][0-9]*',name) or name in seen:
            raise ValueError('duplicate or unversioned profile')
        seen.add(name)
        known=p['known']
        strike=p['strike']
        if (any(type(p[k])!=int for k in ('level','hit_die','slot_level','slots'))
            or p['level']!=3 or p['hit_die'] not in (6,8,10,12)
            or p['casting'] not in abilities or p['slot_level']!=2 or not 1<=p['slots']<=3
            or p['recovery'] not in ('short','long')
            or type(known)!=list or len(set(known))!=len(known)
            or any(s not in supported or supported[s] not in (0,p['slot_level']) for s in known)
            or set(strike)!={'spell','damage_modifier','push_feet'}
            or strike['spell']!='eldritch-blast' or strike['spell'] not in known
            or strike['damage_modifier'] not in abilities or type(strike['push_feet'])!=int
            or strike['push_feet'] not in (0,5,10)):
            raise ValueError('unsupported profile parameter')
        if 'class' in p and (p['class']!='warlock' or p['hit_die']!=8 or p['casting']!='CHA'
            or p['recovery']!='short' or p['slots']!=2):
            raise ValueError('unsupported warlock chassis')
        if 'lineage' in p and p['lineage']!='custom-darkvision':
            raise ValueError('unsupported lineage')
        ward=p.get('ward',{})
        keys=('hp_per_slot','cold_per_slot','seconds')
        if 'armor-of-agathys' in known:
            if (type(ward)!=dict or set(ward)!=set(keys)
                or any(type(ward[k])!=int or not 0<=ward[k]<=limit
                       for k,limit in zip(keys,(100,100,86400)))
                or not ward['hp_per_slot'] or not ward['seconds']):
                raise ValueError('invalid temporary HP parameters')
        elif 'ward' in p:
            raise ValueError('ward needs its spell')
        vessel='NULL'
        damage='TD_BLUDGEONING'
        if 'wrath' in p:
            w=p['wrath']
            if (type(w)!=dict or set(w)!={'vessel','damage'} or type(w['vessel'])!=str
                or not re.fullmatch("[A-Za-z][A-Za-z0-9' -]{0,62}",w['vessel'])
                or w['damage'] not in ('bludgeoning','cold','fire','thunder')):
                raise ValueError('invalid vessel or wrath damage')
            vessel=json.dumps(w['vessel'])
            damage='TD_'+w['damage'].upper()
        respite=p.get('respite',False)
        if type(respite)!=bool or (respite and 'wrath' not in p):
            raise ValueError('respite needs a bound vessel')
        flight=0
        invisibility=False
        chain='{0}'
        familiar='NULL, 0, 0, 0, 0, {0, false}'
        if 'familiar' in p:
            spec=p['familiar']
            limits={'hp':(1,100),'ac':(1,30),'dex':(-5,10),'walk':(5,30)}
            if (type(spec)!=dict or set(spec)-{'darkvision_feet','devils_sight','chain_attack','fly','invisibility'}!=set(limits)|{'form'}
                or type(spec['form'])!=str or not re.fullmatch('[A-Za-z ]{1,24}',spec['form'])
                or any(type(spec[k])!=int or not lo<=spec[k]<=hi for k,(lo,hi) in limits.items())
                or spec['walk']%5):
                raise ValueError('invalid familiar')
            familiar='"%s", %d, %d, %d, %d'%(spec['form'],spec['hp'],spec['ac'],spec['dex'],spec['walk']//5)
            feet=spec.get('darkvision_feet',0)
            devil=spec.get('devils_sight',False)
            if (type(feet)!=int or not 0<=feet<=600 or feet%5
                or type(devil)!=bool or (devil and not feet)):
                raise ValueError('invalid familiar vision')
            familiar+=', {%d, %s}'%(feet//5,str(devil).lower())
            if 'chain_attack' in spec:
                attack=spec['chain_attack']
                bounds={'to_hit':(-5,20),'piercing_die':(4,12),'bonus':(0,10),'poison_d6':(0,8),'con_dc':(0,30)}
                if (type(attack)!=dict or set(attack)!=set(bounds)
                    or any(type(attack[k])!=int or not lo<=attack[k]<=hi for k,(lo,hi) in bounds.items())
                    or attack['piercing_die']%2 or bool(attack['poison_d6'])!=bool(attack['con_dc'])):
                    raise ValueError('invalid familiar reaction attack')
                chain='{'+', '.join(str(attack[k]) for k in bounds)+'}'
            flight=spec.get('fly',0)
            invisibility=spec.get('invisibility',False)
            if (type(flight)!=int or flight%5 or not 0<=flight<=120 or type(invisibility)!=bool):
                raise ValueError('invalid familiar movement or invisibility')
        familiar+=', %s, %d, %s'%(chain,flight//5,str(invisibility).lower())
        familiar+=', '+('TD_WARLOCK' if 'class' in p else 'TD_CLASS_UNSET')
        familiar+=', '+('TD_CUSTOM_DARKVISION' if 'lineage' in p else 'TD_SPECIES_UNSET')
        grants=p.get('grants',[])
        if (type(grants)!=list or len(set(grants))!=len(grants)
            or any(g not in ('hex','hold-person','misty-step') for g in grants)
            or set(grants)&set(known)):
            raise ValueError('unsupported or duplicate grant')
        grant_list=', '.join(json.dumps(g) for g in grants) or 'NULL'
        lines.append('{"%s", %d, %d, TD_%s, %d, %d, %s, "%s", "%s", TD_%s, %d, {%s}, %d, %d, %d, %s, %s, %s, %s},' %
                     (name,p['level'],p['hit_die'],p['casting'],p['slot_level'],p['slots'],
                      str(p['recovery']=='short').lower(),', '.join(known+grants),strike['spell'],
                      strike['damage_modifier'],strike['push_feet']//5,grant_list,*(ward.get(k,0) for k in keys),vessel,damage,str(respite).lower(),familiar))
    return '\n'.join(lines)+'\n'

if __name__=='__main__':
    Path(sys.argv[2]).write_text(compile_profiles(json.loads(Path(sys.argv[1]).read_text())))
