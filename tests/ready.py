"""RA1. Every declaration, trigger and reaction reopens a disposable campaign."""
from pathlib import Path
import json
import os
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from rehearsal import Rehearsal


def setup(name, style="defense", distance=1, hp=11, profile="guard",pair=False):
    t=Rehearsal(BIN,root/(name+".sqlite"),"river")
    world=BUNDLE
    if style=="archery":
        world=root/"archer.odm.workshop"
        base=Path(__file__).resolve().parents[1]/"fixtures/independent.odm.workshop"
        doc=json.loads(base.read_text())
        doc["treedaleStart"]["items"]={"Longbow":1,"Arrows":2}
        world.write_text(json.dumps(doc))
    t.run("init",world)
    t.run("actor-add","river","River","2","16","14","14","10","12","8")
    t.act("begin","start","fighter athletics perception "+style)
    reject(t,"ready","reach attack")
    if style=="archery":
        t.act("equip","equip","Longbow")
    t.run("npc-add","watch","Watch","Haven" if style=="archery" else "Willowbank",profile,str(hp),"1" if profile=="archmage" else "0","0")
    t.run("npc-goal","watch","hunt")
    if pair:
        t.run("npc-add","other","Other","Willowbank","guard")
        t.act("fight","fight","watch,other","--dice","19","10","1")
    else:
        t.act("fight","fight","watch","--dice","19","1")
    with sqlite3.connect(t.save) as db:
        if pair:
            db.execute("UPDATE encounter_fighter SET x=4,y=3 WHERE seat=2")
        db.execute("UPDATE encounter_fighter SET x=? WHERE seat=1",(3+distance,))
    return t


def reject(t,*args):
    t.run("dm","act","bad","river",*args,fail=True)


def arm(t,plan):
    result=t.act("declare","ready",plan)
    assert result["readied"]==plan and not result["reactionPending"]
    view=t.state()
    assert view['readied']==plan and view['yourTurn']['spent'] and view['yourTurn']['reaction']
    reject(t,"attack","watch")
    reject(t,"release")
    t.act("done","end-turn")


def prompt(t,*args):
    result=t.act("cue",*args)
    native=json.loads(t.run("look-json"))
    assert native["reaction_pending"] and native["readied"]==result["readied"]
    assert result['next']=='release or pass-ready' and result['reactionPending'],result
    assert t.state()['reactionPending'] and t.dm('look','self')['reactionPending']
    reject(t,"npc-turn")
    reject(t,"pass-ready","watch")
    reject(t,"release","watch")
    return result


def approaching():
    t=setup("close",distance=3)
    reject(t,"ready","reach shoot")
    reject(t,"ready","bogus attack")
    reject(t,"ready","reach step 29,2")
    arm(t,"reach attack watch")
    before=t.state()['self']['hp']
    cue=prompt(t,"npc-turn")
    assert t.state()['self']['hp']==before and cue['elapsed']==0
    strike=t.act("react","release","--dice","18","1")
    assert strike['attack']['hit'] and strike['next']=='enemy turn',strike
    assert not strike['visible'][0]['reaction'] and 'readied' not in t.state()
    reject(t,"release")
    t.act("continue","npc-turn","--dice","1")
    assert t.state()['yourTurn']['reaction']
    assert cue==t.dm("receipt","cue")


def after_attack():
    t=setup("after")
    arm(t,"attack attack")
    prompt(t,"enemy-melee","--dice","1")
    result=t.act("counter","release","--dice","1")
    assert not result['attack']['hit'] and result['elapsed']==6
    assert 'readied' not in t.state() and not t.state()['yourTurn']['spent']
    reject(t,"pass-ready")
    t=setup("ignore")
    arm(t,"attack attack")
    prompt(t,"npc-turn","--dice","1")
    t.act("ignore","pass-ready")
    assert 'readied' not in t.state() and t.state()['yourTurn']['reaction']


def movement():
    t=setup("runner")
    arm(t,"attack step 2,4")
    prompt(t,"npc-melee","--dice","1")
    reject(t,'release','--dice','1','1')
    result=t.act("move","release","--dice","1")
    assert result['visible'][0]['at']==[2,4] and t.state()['yourTurn']['feet']==30,result


def archery():
    t=setup("archer","archery",distance=5)
    arm(t,"move shoot")
    cue=prompt(t,"enemy-turn")
    assert cue['visible'][1]['at'][0]==7, cue
    shot=t.act("fire","release","--dice","18","1")
    assert shot["items"]==[["Arrows",-1]]
    assert shot['attack']['hit'] and shot['next']=='enemy turn',shot
    t.act("resume","enemy-turn","--dice","1")
    assert 'readied' not in t.state()


def kill():
    t=setup("kill",distance=2,hp=1)
    arm(t,"reach attack")
    prompt(t,"npc-turn")
    t.act("finish","release","--dice","18","2")
    assert not t.state()['self']['combat'] and 'readied' not in t.state()
    with sqlite3.connect(t.save) as db:
        assert not db.execute("SELECT * FROM encounter_ready").fetchall()


def resources():
    t=setup("surge")
    t.act("arm","ready","reach attack")
    t.act("surge","action-surge")
    reject(t,"ready","attack attack")
    t.act("strike","attack","watch","--dice","1")
    t.act("end","end-turn")
    t.act("foe","npc-melee","--dice","1")
    assert "readied" not in t.state()
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET reaction=0 WHERE seat=0")
    reject(t,"ready","attack attack")

    t=setup("decline","archery",distance=5)
    arm(t,"move shoot")
    prompt(t,"npc-turn")
    first=t.act("skip","pass-ready")
    assert first["visible"][0]["reaction"] and not first["reactionPending"]
    second=t.act("again","npc-turn")
    assert second["reactionPending"] and second["visible"][1]["at"][0]==6
    t.act("fire","release","--dice","1")
    assert t.act("finish","npc-turn","--dice","1")["elapsed"]==6


def senses():
    t=setup("spell",profile="archmage",hp=60)
    arm(t,"cast attack")
    cue=prompt(t,"npc-cast","magic-missile","--dice","1","1","1")
    assert cue["hpDelta"]==-6
    t.act("counter","release","--dice","1")

    t=setup("dark",distance=2)
    with sqlite3.connect(t.save) as db:
        db.execute("INSERT INTO scene SELECT location_id,'Darkness.',0 FROM play_state")
    arm(t,"reach attack")
    result=t.act("unseen","npc-turn","--dice","1")
    assert "readied" not in result and "reactionPending" not in result
    assert "Watch" not in str(result)

    t=setup("wall","archery",distance=4)
    t.run("terrain","Haven","5","4","wall")
    arm(t,"sight shoot")
    cue=prompt(t,"npc-turn")
    assert len(cue["visible"])==2
    t.act("decline","pass-ready")


def multiple():
    t=setup("pair",pair=True)
    arm(t,"attack attack other")
    miss=t.act("first","npc-melee","--dice","1")
    assert not miss["reactionPending"] and miss["next"]=="enemy turn"
    prompt(t,"npc-melee","--dice","1")
    t.act("single","release","--dice","18","2")
    with sqlite3.connect(t.save) as db:
        hp=dict(db.execute("SELECT id,hp FROM npc_combatant"))
        assert hp["watch"]==11 and hp["other"]<11

    t=setup("spent",pair=True)
    arm(t,"attack attack")
    prompt(t,"npc-melee","--dice","1")
    hit=t.act("first","release","--dice","1")
    assert not hit["visible"][0]["reaction"] and hit["next"]=="enemy turn"
    reject(t,"release")
    t.act("second","npc-melee","--dice","1")
    assert t.state()["yourTurn"]["reaction"]


def legacy():
    os.environ["TREEDALE_TURN_MODE"]="classic"
    try:
        t=setup("legacy")
    finally:
        del os.environ["TREEDALE_TURN_MODE"]
    with sqlite3.connect(t.save) as db:
        assert not db.execute("SELECT 1 FROM sqlite_schema WHERE name='encounter_ready'").fetchone()
    assert t.act("arm","ready","attack attack")["next"]=="enemy turn"
    prompt(t,"npc-melee","--dice","1")
    t.act("respond","release","--dice","1")
    assert "readied" not in t.state()


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    approaching()
    after_attack()
    movement()
    archery()
    kill()
    resources()
    senses()
    multiple()
    legacy()
print("Readied weapons, movement, triggers, rejection, expiry and recovery passed.")
