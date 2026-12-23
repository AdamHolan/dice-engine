"""F4. Second Wind in combat, exploration and interrupted expedition rests."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from rehearsal import Rehearsal


def start(name, level=1, profile="fighter athletics perception defense", world=BUNDLE):
    t = Rehearsal(BIN, root / (name + ".sqlite"), "river")
    t.run("init", world)
    t.run("actor-add", "river", "River", str(level), "16", "14", "14", "10", "12", "8")
    t.act("begin", "start", profile)
    return t


def reject(t, *args):
    t.run("dm", "act", "invalid", "river", "second-wind", *args, fail=True)


def available(t, count):
    assert t.state()["secondWind"] == t.dm("look", "self")["secondWind"] == count
    assert json.loads(t.run("look-json"))["character"]["second_wind"] == count


def wound(t, hp):
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE play_state SET hp=?,caltrops_wound=1", (hp,))


def explore():
    t = start("rest", 3, "fighter athletics history")
    available(t, 1)
    wound(t, 5)
    reject(t, "other")
    reject(t, "--dice", "11")
    reject(t, "--dice", "3", "2")
    wind = t.act("heal", "second-wind", "--dice", "10")
    assert wind["secondWind"] == 0 and wind["hpDelta"] == 13 and wind["elapsed"] == 6
    assert wind["healing"] == dict(amount=13, restored=13, status="resolved", bonusSpent=False)
    with sqlite3.connect(t.save) as db:
        assert db.execute("SELECT hp,hit_dice,caltrops_wound FROM play_state").fetchone() == (18,3,0)
        detail = json.loads(db.execute("SELECT details FROM game_event WHERE id='heal'").fetchone()[0])
        assert detail["healing"]["ability"] == "second-wind" and detail["second_wind"] == 0
        assert any(event["rule"] == "second-wind" for event in detail["rule_events"])
    available(t, 0)
    reject(t)
    assert t.act("rest", "short-rest", "0")["secondWind"] == 1
    available(t, 1)
    assert t.dm("receipt", "heal") == wind
    assert t.act("cap", "second-wind", "--dice", "10")["healing"]["restored"] == 10
    assert t.act("sleep", "long-rest")["secondWind"] == 1
    available(t, 1)
    assert t.act("full", "second-wind", "--dice", "1")["healing"]["restored"] == 0
    t.run("dm", "act", "again", "river", "long-rest", fail=True)
    available(t, 0)
    reject(start("caster", profile="caster"))
    down = start("down")
    wound(down, 0)
    reject(down)
    available(down, 1)


def combat():
    t = start("battle")
    t.run("npc-add", "watch", "Watch", "Willowbank", "guard")
    t.act("fight", "fight", "watch", "--dice", "2", "18")
    reject(t)
    damage = t.act("hit", "enemy-melee", "--dice", "19", "6")
    assert damage["hpDelta"] == -7
    wind = t.act("rally", "second-wind", "--dice", "3")
    assert wind["elapsed"] == 0 and wind["healing"] == dict(amount=4, restored=4, status="resolved", bonusSpent=True)
    assert wind["hpDelta"] == 4 and not next(a for a in wind["visible"] if a["name"] == "self")["spent"]
    reject(t)
    t.act("swing", "attack", "watch", "--dice", "1")
    t.act("done", "end-turn")
    t.act("miss", "enemy-melee", "--dice", "1")
    reject(t)
    available(t, 0)
    t.act("withdraw", "withdraw", "Willowbank Granary")
    available(t, 0)

    # Shove records a spent main action and keeps the turn open.
    t = start("spent")
    wound(t, 3)
    t.run("npc-add", "watch", "Watch", "Willowbank", "guard")
    t.act("fight", "fight", "watch", "--dice", "19", "1")
    t.act("contest", "shove", "watch", "--dice", "1", "20")
    heal = t.act("recover", "second-wind", "--dice", "4")
    player = next(a for a in heal["visible"] if a["name"] == "self")
    assert player["spent"] and player["turn"] and player["reaction"] and heal["hpDelta"] == 5
    t.run("dm", "act", "extra", "river", "attack", "watch", fail=True)
    t.act("end", "end-turn")

    t = start("second", 2, "fighter athletics perception two-weapon-fighting")
    for i, (action, item) in enumerate([("unequip","Shield"), ("unequip","Longsword"),
                                        ("equip","Handaxe"), ("equip-off","Handaxe")]):
        t.act(f"gear{i}", action, item)
    t.run("npc-add", "watch", "Watch", "Willowbank", "guard")
    t.act("fight", "fight", "watch", "--dice", "19", "1")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET bonus=2 WHERE seat=0")
    reject(t)
    available(t, 1)
    t.act("pass", "end-turn")
    t.act("hurt", "enemy-melee", "--dice", "19", "5")
    assert t.act("use", "second-wind", "--dice", "1")["hpDelta"] == 3
    t.run("dm", "act", "dual", "river", "dual-attack", "watch", fail=True)
    t.act("one", "attack", "watch", "--dice", "1")


def blocked():
    t = start("chilled")
    t.run("npc-add", "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    t.act("fight", "fight", "mage", "--dice", "18", "1")
    t.act("leave", "disengage")
    t.act("step", "step", "1,4")
    t.act("end", "end-turn")
    t.act("chill", "enemy-cast", "chill-touch", "--dice", "18", "1", "1", "1", "1")
    t.act("disengage", "disengage")
    wind = t.act("blocked", "second-wind", "--dice", "9")
    assert wind["healing"] == dict(amount=10, restored=0, status="blocked", bonusSpent=True)
    assert "hpDelta" not in wind and wind["secondWind"] == 0
    available(t, 0)
    assert t.state()["self"]["hp"] == 8


def interrupted():
    t = start("expedition", world=ROOT / "fixtures/expedition.odm.workshop")
    t.act("up", "move", "Ridge")
    wound(t, 3)
    t.act("heal", "second-wind", "--dice", "2")
    t.act("enter", "move", "Gallery", "--dice", "6")
    for key, action in (("short","short-rest"), ("long","long-rest")):
        cut = t.act(key, action, "--dice", "1")
        assert cut["interrupted"] and cut["elapsed"] == 1800 and "secondWind" not in cut
        available(t, 0)
        reject(t)
    assert t.act("finish", "short-rest", "--dice", "1", "1")["secondWind"] == 1
    available(t, 1)


with tempfile.TemporaryDirectory(prefix="second-wind-") as folder:
    root = Path(folder)
    explore()
    combat()
    blocked()
    interrupted()
    print("Second Wind levels 1–3, healing, bonus limits, blocking, rest, interruption and replay passed.")
