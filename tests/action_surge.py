"""F5. Resource turns, optional attacks and Action Surge across fresh processes."""
import os
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from rehearsal import Rehearsal


def start(name, level=2, profile="fighter athletics perception defense", world=BUNDLE):
    t = Rehearsal(BIN, root / (name + ".sqlite"), "river")
    t.run("init", world)
    t.run("actor-add", "river", "River", str(level), "16", "14", "14", "10", "12", "8")
    t.act("begin", "start", profile)
    return t



def reject(t, *args):
    t.run("dm", "act", "bad", "river", *args, fail=True)


def fight(t, location="Willowbank", hp="11"):
    t.run("npc-add", "watch", "Watch", location, "guard", hp, "0", "0")
    t.act("fight", "fight", "watch", "--dice", "19", "1")


def turn(t):
    result = t.state()["yourTurn"]
    assert result == t.dm("look", "self")["yourTurn"]
    native = json.loads(t.run("look-json"))
    player = next(row for row in native["actors"] if row["kind"] == "player")
    assert player["current"] and player["action_spent"] == result["spent"]
    assert player["offhand_ready"] == result["offhand"] and player["bonus_available"] == result["bonus"]
    assert native["character"].get("can_surge", False) == result["canSurge"]
    return result


def exhausted(t):
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET remaining=0,reaction=0 WHERE seat=0")


def mixed():
    t = start("mixed")
    reject(t, "action-surge")
    fight(t)
    reject(t, "action-surge")
    t.act("a", "attack", "watch", "--dice", "1")
    reject(t, "enemy-turn")
    reject(t, "attack", "watch")
    t.act("walk", "step", "3,5")
    t.act("heal", "second-wind", "--dice", "3")
    before = turn(t)
    assert before["spent"] and before["canSurge"] and not before["bonus"] and before["feet"] == 25, before
    reject(t, "action-surge", "watch")
    reject(t, "action-surge", "--dice", "1")
    surge = t.act("extra", "action-surge")
    assert surge["actionSurge"] == 0 and not surge["elapsed"]
    assert turn(t) == dict(before, spent=0, canSurge=0)
    reject(t, "action-surge")
    t.act("b", "disengage")
    reject(t, "action-surge")
    assert turn(t)["disengaged"]
    t.act("away", "step", "1,4")
    t.act("pass", "end-turn")
    assert "yourTurn" not in t.state()
    reject(t, "action-surge")
    t.act("next", "enemy-turn")
    assert not turn(t)["spent"] and not turn(t)["disengaged"]
    t.act("exit", "withdraw", "Willowbank Granary")
    assert t.state()["actionSurge"] == 0
    assert t.act("sleep", "long-rest")["actionSurge"] == 1
    assert t.dm("receipt", "extra") == surge


def automatic():
    t = start("auto", 3)
    fight(t)
    exhausted(t)
    t.act("safe", "disengage")
    t.act("surge", "action-surge")
    assert turn(t)["disengaged"] and not turn(t)["reaction"] and not turn(t)["feet"]
    t.act("hit", "attack", "watch", "--dice", "1")
    assert turn(t)["bonus"]
    t.act("heal", "second-wind", "--dice", "1")
    assert "yourTurn" not in t.state()
    reject(t, "end-turn")
    t.act("enemy", "enemy-melee", "--dice", "1")
    assert turn(t)["reaction"] and turn(t)["feet"] == 30


def split():
    t = start("pair", 1, "fighter athletics perception two-weapon-fighting")
    for i, (action, item) in enumerate([("unequip","Shield"), ("unequip","Longsword"),
                                        ("equip","Handaxe"), ("equip-off","Handaxe")]):
        t.act(f"gear{i}", action, item)
    fight(t)
    reject(t, "offhand", "watch")
    t.act("one", "attack", "watch", "--dice", "1")
    assert turn(t)["offhand"]
    reject(t, "action-surge")
    t.act("sidestep", "step", "3,5")
    assert turn(t)["offhand"]
    strike = t.act("two", "offhand", "watch", "--dice", "18", "3")
    assert strike["offhand"]["damage"] == 6 and strike["offhand"]["bonusSpent"]
    assert not turn(t)["offhand"] and not turn(t)["bonus"]
    reject(t, "offhand", "watch")
    reject(t, "second-wind")
    t.act("pass", "end-turn")


def other():
    t = start("other", 1, "caster")
    fight(t)
    t.act("one", "attack", "watch", "--dice", "1")
    assert turn(t)["spent"]
    reject(t, "action-surge")
    t.act("walk", "step", "3,5")
    t.act("pass", "end-turn")
    t.act("foe", "enemy-melee", "--dice", "1")
    t.act("spell", "cast", "magic-missile", "--dice", "1", "1", "1")
    reject(t, "cast", "shield-of-faith")
    assert turn(t)["spent"]


def last_step():
    t = start("walk", 1)
    fight(t)
    t.act("a", "attack", "watch", "--dice", "1")
    t.act("heal", "second-wind", "--dice", "1")
    for i in range(6):
        assert turn(t)["feet"] == 30 - 5*i
        step = t.act(f"step{i}", "step", "3,4" if i % 2 else "3,5")
    assert step["next"] == "enemy turn"
    assert "yourTurn" not in t.state()


def bonus_last():
    t = start("bonus", 1, "caster")
    fight(t)
    exhausted(t)
    t.act("hit", "attack", "watch", "--dice", "1")
    assert turn(t)["bonus"]
    assert t.act("shield", "cast", "shield-of-faith")["next"] == "enemy turn"


def interrupted():
    t = start("expedition", world=ROOT / "fixtures/expedition.odm.workshop")
    fight(t, "Landing", "1")
    t.act("miss", "attack", "watch", "--dice", "1")
    t.act("boost", "action-surge")
    t.act("hit", "attack", "watch", "--dice", "19")
    t.act("up", "move", "Ridge")
    t.act("enter", "move", "Gallery", "--dice", "6")
    for action in ("short-rest", "long-rest"):
        assert t.act(action, action, "--dice", "1")["interrupted"]
        assert not t.state()["actionSurge"]
    assert t.act("finish", "short-rest", "--dice", "1", "1")["actionSurge"]


with tempfile.TemporaryDirectory(prefix="resource-turns-") as folder:
    root = Path(folder)
    assert not os.getenv("TREEDALE_TURN_MODE")
    mixed()
    automatic()
    split()
    other()
    last_step()
    bonus_last()
    interrupted()
    t = start("legacy", 1)
    os.environ["TREEDALE_TURN_MODE"] = "classic"
    fight(t)
    del os.environ["TREEDALE_TURN_MODE"]
    t.act("miss", "attack", "watch", "--dice", "1")
    t.act("enemy", "enemy-melee", "--dice", "1")
    print("Resource turns and Action Surge passed")
