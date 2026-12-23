"""F1. Start-event class choices, effective checks, combat and rest across processes."""
import json
from pathlib import Path
import sys
import tempfile

from smoke import BIN, BUNDLE, run

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from rehearsal import Rehearsal

PROFILE="fighter athletics perception"


def setup(root, level, *extra, world=BUNDLE):
    save=root/f"level-{level}.sqlite"
    t=Rehearsal(BIN,save,"cadet")
    t.run("init",world)
    t.run("actor-add","cadet","River",str(level),"16","14","14","10","12","8","medicine",*extra)
    return t


def reject(t, target):
    t.run("dm","act","bad","cadet","start",target,fail=True)


def verify(t, level, profile=PROFILE):
    t.act("begin","start",profile)
    t.run("dm","act","begin","cadet","start","fighter survival history",fail=True)
    view=json.loads(t.run("look-json"))
    actor=view["character"]
    assert actor["class"]=="fighter" and actor["hit_die"]==10 and actor["hit_dice"]==level
    assert actor["max_hp"]==view["hp"]==12+(level-1)*8
    assert actor["sneak_attack_d6"]==0 and actor["proficiency_bonus"]==2
    assert not any(view["spell_slots"]) and not view["known_spells"]
    assert "Fighter" in t.run("actor","cadet")
    sheet=t.dm("look","self")
    assert sheet["saves"]==dict(str=5,dex=2,con=4,int=0,wis=1,cha=-1)
    assert set(sheet["trainedSkills"])=={"medicine",*profile.split()[1:]}
    assert t.state()["class"]=="fighter" and t.state()["hitDice"]==level
    for stat,modifier in sheet["saves"].items():
        roll=json.loads(t.run("play-json","save-"+stat,"cadet","save",stat+" 14","--dice","10"))
        assert roll["details"]["save"]["total"]==10+modifier
    t.run("dm","act","magic","cadet","cast","magic-missile",fail=True)


def recover(t):
    t.run("npc-add","watch","Watch Officer","Willowbank","guard")
    t.act("fight","fight","watch","--dice","2","18")
    hit=t.act("wound","enemy-melee","--dice","18","6")
    assert hit["hpDelta"]<0
    t.act("escape","withdraw","Willowbank Granary")
    t.run("dm","act","bad","cadet","short-rest","1","--dice","11",fail=True)
    assert t.act("spend","short-rest","1","--dice","10")["hpDelta"]==-hit["hpDelta"]
    assert t.state()["hitDice"]==2
    t.act("sleep","long-rest")
    assert t.state()["hitDice"]==3 and t.state()["self"]["hp"]==28
    assert t.dm("look","self")["trainedSkills"]["athletics"]==5


with tempfile.TemporaryDirectory(prefix="fighter-") as folder:
    root=Path(folder)
    t=setup(root,1)
    for invalid in ("fighter","fighter athletics","fighter athletics athletics",
                    "fighter arcana perception","fighter medicine athletics",
                    "fighter athletics perception stealth","fighter  athletics perception"):
        reject(t,invalid)
    verify(t,1)
    assert t.act("climb","check","athletics","15","--dice","10")["success"]
    t=setup(root,2,world=ROOT/"fixtures/independent.odm.workshop")
    verify(t,2,"fighter animal-handling survival")
    assert t.state()["surroundings"]["location"]=="Haven"
    t=setup(root,3)
    verify(t,3)
    recover(t)
    reject(setup(root,4),PROFILE)
    for i,choice in enumerate(("--rogue","athletics")):
        d=root/str(i)
        d.mkdir()
        reject(setup(d,1,choice),PROFILE)
    print("Fighter levels 1–3, skills, saves, HP, rest, independent start and replay passed.")
