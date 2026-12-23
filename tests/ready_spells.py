"""RA2. Hold, interrupt and release through independent native processes."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from rehearsal import Rehearsal


def fight(name, *, profile="caster", distance=1, counter=0, late=False, unprepare=False):
    t=Rehearsal(BIN,root/(name+".sqlite"),"hero")
    t.run("init",BUNDLE)
    t.run("actor-add","hero","Reed","3","14","14","18","16","12","18")
    t.act("begin","start",profile)
    if unprepare:
        t.act("remove","unprepare-spell","magic-missile")
    t.run("npc-add","mage","Mage","Willowbank","archmage","90","0",str(counter))
    t.run("npc-goal","mage","hunt")
    t.act("fight","fight","mage","--dice",*(["1","19"] if late else ["19","1"]))
    if late:
        t.act("first","npc-melee","--dice","1")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET x=? WHERE seat=1",(3+distance,))
    return t


def reject(t,*args):
    t.run("dm","act","bad","hero",*args,fail=True)


def view(t):
    return json.loads(t.run("look-json"))


def hp(t):
    with sqlite3.connect(t.save) as db:
        return db.execute("SELECT hp FROM npc_combatant WHERE id='mage'").fetchone()[0]


def arm(t,spell,trigger="attack",level=0):
    before=view(t)["spell_slots"]
    plan=trigger+" cast "+spell+" mage"
    result=t.act("arm","ready",plan)
    assert result["cast"]=="held" and not result["reactionPending"],result
    assert t.state()["readied"]==plan and t.state()["yourTurn"]["spent"]
    assert hp(t)==90 and view(t)["concentration"]=="Readied spell"
    if level:
        before[level-1]-=1
    assert before==view(t)["spell_slots"]
    reject(t,"release")
    t.act("end","end-turn")
    assert view(t)["concentration"]=="Readied spell"
    return before


def release(t,slots,*faces):
    assert t.state()["reactionPending"]
    reject(t,"release","--dice","1","1","1","1","1","1","1","1","1")
    assert t.state()["reactionPending"]
    t.act("release","release","--dice",*map(str,faces))
    assert view(t)["spell_slots"]==slots
    assert "readied" not in t.state() and not view(t)["concentration"]
    reject(t,"release")


def direct():
    t=fight("bolt",distance=5)
    slots=arm(t,"fire-bolt","move")
    t.act("step","npc-turn")
    release(t,slots,18,6)
    assert hp(t)==84
    t.act("continue","npc-turn","--dice","1")
    t=fight("wounds",distance=3)
    slots=arm(t,"inflict-wounds@2","reach",2)
    t.act("step","npc-turn")
    release(t,slots,18,2,4,6,8)
    assert hp(t)==70
    t=fight("shock",distance=3)
    slots=arm(t,"shocking-grasp","reach")
    t.act("step","npc-turn")
    release(t,slots,18,3)
    t.act("continue","npc-turn","--dice","1")
    t=fight("save")
    slots=arm(t,"sacred-flame")
    t.act("strike","npc-melee","--dice","1")
    release(t,slots,1,4)
    assert hp(t)==86
    t=fight("warlock",profile="dao-v13",distance=5)
    slots=arm(t,"eldritch-blast","move")
    t.act("step","npc-turn")
    release(t,slots,18,5)
    assert hp(t)==81


def concentration():
    for success in (True,False):
        t=fight("save"+str(success),late=True)
        slots=arm(t,"magic-missile@2",level=2)
        hit=t.act("hit","enemy-melee","--dice","18","1","19" if success else "1")
        assert hit["hpDelta"]<0
        if success:
            release(t,slots,1,1,1,1)
            assert hp(t)==82
        else:
            assert "readied" not in t.state() and not view(t)["concentration"]
            reject(t,"release")
            assert hp(t)==90 and view(t)["spell_slots"]==slots
    t=fight("pass")
    slots=arm(t,"guiding-bolt",level=1)
    t.act("cue","npc-melee","--dice","1")
    t.act("skip","pass-ready")
    assert not view(t)["concentration"] and "readied" not in t.state()
    assert view(t)["spell_slots"]==slots and hp(t)==90 and t.state()["yourTurn"]["reaction"]
    t=fight("drop")
    slots=arm(t,"inflict-wounds",level=1)
    t.act("drop","end-concentration")
    assert "readied" not in t.state() and view(t)["spell_slots"]==slots
    t.act("hit","npc-melee","--dice","18","1")
    reject(t,"release")


def costs():
    # Only one slot. The enemy gains countering capacity after the casting.
    t=fight("last")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE play_state SET slots_one=1")
    slots=arm(t,"magic-missile",level=1)
    t.act("cue","npc-melee","--dice","1")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE npc_combatant SET slots_three=1")
    release(t,slots,1,2,3)
    assert hp(t)==81 and slots[0]==0
    assert t.act("again","ready","attack cast fire-bolt")["cast"]=="countered"
    t=fight("rays",distance=6)
    slots=arm(t,"scorching-ray","move",2)
    t.act("step","npc-turn")
    t.act("skip","pass-ready")
    assert view(t)["concentration"]=="Readied spell"
    t.act("step2","npc-turn")
    release(t,slots,18,1,2,18,3,4,18,5,6)
    assert hp(t)==69
    t=fight("counter",counter=1)
    for invalid in ("fire-bolt@1","magic-missile@0","inflict-wounds@3","fireball","healing-word","unknown"):
        reject(t,"ready","attack cast "+invalid)
    before=view(t)["spell_slots"]
    result=t.act("counter","ready","attack cast magic-missile")
    assert result["cast"]=="countered" and "readied" not in t.state()
    assert view(t)["spell_slots"][0]==before[0]-1 and not view(t)["concentration"]
    assert t.state()["yourTurn"]["spent"]
    t=fight("book",unprepare=True)
    reject(t,"ready","attack cast magic-missile")
    t=fight("bonus")
    t.act("bless","cast","shield-of-faith")
    reject(t,"ready","attack cast inflict-wounds")
    assert view(t)["concentration"]=="Shield of Faith"
    arm(t,"fire-bolt")
    t=fight("locked")
    t.act("arm","ready","attack cast inflict-wounds")
    reject(t,"cast","shield-of-faith")


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    direct()
    concentration()
    costs()
print("Readied direct spells, release costs, Counterspell, concentration, decline and reload passed.")
