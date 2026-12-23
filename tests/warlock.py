"""Audit the toll character through real CLI saves and action receipts."""
import json
import tempfile
from pathlib import Path
from smoke import run, BUNDLE
from willowbank import play
from healing import spell_result
from hazards import add_mage
from spell_slots import look

build = json.loads((Path(__file__).resolve().parents[1]/'fixtures/warlock.json').read_text())
scores = build['point_buy'].copy()
cost = [0,1,2,3,4,5,7,9]
assert len(scores)==6 and all(8<=v<=15 for v in scores)
assert sum(cost[v-8] for v in scores)==27
assert build['bonuses']=={'custom_lineage_cha':2,'fey_touched_cha':1}
scores[-1] += sum(build['bonuses'].values())
assert scores==[8,14,14,8,12,18]
skills = build['class_skills'] + build['background_skills']
trained = dict(deception=6,intimidation=6,insight=3,persuasion=6)


def setup(name, profile=build['profile']):
    s = root/(name+'.sqlite')
    run('init',s,BUNDLE)
    run('actor-add',s,'worker','Trial',str(build['level']),*map(str,scores),*skills)
    play(s,'arrival','start',profile)
    return s


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    old = look(setup('old','dao-v12'))['character']
    assert old['class']=='unset' and old['abilities']['wis']['save']==1 and old['armor_class']==12
    s = setup('sheet')
    v = look(s)
    a = v['character']
    assert a['class']=='warlock' and a['species']=='custom-lineage' and not a['fey_ancestry']
    assert a['darkvision_feet']==60 and a['passive_perception']==11 and a['initiative_modifier']==2
    assert a['max_hp']==v['hp']==24 and a['hit_die']==8 and a['hit_dice']==3 and a['armor_class']==13
    assert [stat['score'] for stat in a['abilities'].values()]==scores
    assert {k:x['modifier'] for k,x in a['skills'].items() if x['proficient']}==trained
    assert v['spell_attack']==6 and v['spell_dc']==14 and v['spell_slots']==[0,2]+[0]*7
    assert set(v['known_spells'].split(', '))==set(build['cantrips']+build['known']+build['feat_spells'])
    assert v['free_casts']=={'hex':1,'misty-step':1}
    sheet = json.loads(run('dm',s,'look','self'))
    assert sheet['trainedSkills']==trained and sheet['spellAttack']==6 and sheet['spellDC']==14
    assert sheet['saves']==dict(str=-1,dex=2,con=2,int=-1,wis=3,cha=6)
    assert 'WIS +3 CHA +6' in run('actor',s,'worker')
    for ability,modifier in sheet['saves'].items():
        save = spell_result(s,'s-'+ability,'save',ability+' '+str(10+modifier),10)['details']['save']
        assert save['success'] and save['modifier']==modifier
    for skill,modifier in trained.items():
        assert 'success' in run('check',s,skill,'worker',skill,str(10+modifier),'--dice','10')
    play(s,'bad','species','half-elf',fail=True)
    inv = run('inventory',s)
    for item in ('Leather [equipped]','2 x Dagger','20 x Arrows','Arcane Focus','Brass brazier','2 x Familiar incense'):
        assert item in inv
    play(s,'off','unequip','Leather')
    assert look(s)['character']['armor_class']==12
    play(s,'on','equip','Leather')
    assert look(s)['character']['armor_class']==13
    play(s,'call','ritual',build['ritual'])
    assert '1 x Familiar incense' in run('inventory',s)
    assert look(s)['spell_slots'][1]==2 and look(s)['familiar'].endswith('10/10')
    print('Toll sheet, legacy isolation, saves, skill checks, armor and ritual supplies passed')

    s=setup('saves')
    run('npc-add',s,'mage','Wizard','Willowbank','archmage','99','0','0')
    spell_result(s,'fight','fight','mage',1,19)
    event, = spell_result(s,'resist','enemy-cast','hold-person',14)['details']['condition_events']
    assert event['type']=='condition-resisted' and event['dc']==17,event
    attack=spell_result(s,'stab','attack','mage',18,3)['details']['weapon_attack']
    assert attack['weapon']=='Dagger' and attack['attack_total']==22 and attack['damage']==5,attack

    s=setup('casting')
    add_mage(s,9)
    play(s,'fireball','cast','fireball 9,4',fail=True)
    play(s,'hex','cast','hex dex mage')
    hit=spell_result(s,'hit','cast','eldritch-blast wrath push5 mage',18,4,3)['details']
    beam,=hit['spell_attacks']['attacks']
    assert beam['total']==24 and beam['damage']==13 and hit['forced_moves'][0]['moved_feet']==5
    play(s,'wait','enemy-turn')
    play(s,'jump','cast','misty-step 4,4')
    play(s,'pass','end-turn')
    play(s,'wait2','enemy-turn')
    event,=spell_result(s,'hold','cast','hold-person mage',20)['details']['condition_events']
    assert event['dc']==14
    play(s,'wait3','enemy-turn')
    play(s,'leave','withdraw','Willowbank Granary')
    assert look(s)['spell_slots'][1]==1
    play(s,'rest','short-rest')
    assert look(s)['spell_slots'][1]==2 and look(s)['free_casts']=={'hex':0,'misty-step':0}
    play(s,'long','long-rest')
    assert look(s)['free_casts']=={'hex':1,'misty-step':1}
    print('Combat Wisdom save, dagger, spell DC, Blast, Hex, push, grants and rest economy passed')
