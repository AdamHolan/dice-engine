"""F6. Separate CLI processes, disposable player sheets and deterministic attacks."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from rehearsal import Rehearsal

PROFILE = "fighter athletics perception"


def create(name, level=3, items=None):
    t = Rehearsal(BIN, root / (name + ".sqlite"), "cadet")
    world = BUNDLE
    if items is not None:
        data = json.loads((ROOT / "fixtures/independent.odm.workshop").read_text())
        data["treedaleStart"]["items"] = items
        world = root / (name + ".odm.workshop")
        world.write_text(json.dumps(data))
    t.run("init", world)
    t.run("actor-add", "cadet", "River", str(level), "16", "14", "14", "10", "12", "8")
    return t


def fight(t, place="Willowbank", confused=False):
    t.run("npc-add", "watch", "Watch", place, "guard")
    if confused:
        with sqlite3.connect(t.save) as db:
            db.execute("INSERT INTO contagion_effect VALUES('watch','cadet',2,4,604800,14,1,3)")
    t.act("fight", "fight", "watch", "--dice", "19", "1")


def strike(t, key, *faces, action="attack"):
    return t.act(key, action, "watch", "--dice", *map(str, faces))


with tempfile.TemporaryDirectory(prefix="champion-") as folder:
    root = Path(folder)
    for level in (1, 2, 3):
        t = create("plain" + str(level), level)
        for suffix in ("champion defense", "champion champion", "defense champion extra",
                       "defense  champion", "unknown champion", "defense ", "champion "):
            t.run("dm", "act", "bad", "cadet", "start", PROFILE + " " + suffix, fail=True)
        if level < 3:
            t.run("dm", "act", "bad", "cadet", "start", PROFILE + " defense champion", fail=True)
        t.act("open", "start", PROFILE + " defense")
        assert "archetype" not in t.state()
        fight(t)
        assert not strike(t, "plain", 19, 3)["attack"]["critical"]

    t = create("champion")
    t.act("open", "start", PROFILE + " dueling champion")
    for sheet in (t.state(), t.dm("look", "self")):
        assert sheet["archetype"] == "champion" and sheet["weaponCriticalMin"] == 19
        assert sheet["style"] == "dueling" and sheet["actionSurge"] == 1
    native = json.loads(t.run("look-json"))["character"]
    assert native["archetype"] == "champion" and native["weapon_critical_min"] == 19
    assert "Champion" in t.run("actor", "cadet")
    fight(t)
    first = strike(t, "normal", 18, 1)["attack"]
    assert not first["critical"] and first["damage"] == 6
    t.act("again", "action-surge")
    t.run("dm", "act", "short", "cadet", "attack", "watch", "--dice", "19", "2", fail=True)
    assert not t.state()["yourTurn"]["spent"]
    crit = strike(t, "hit", 19, 2, 3)["attack"]
    assert crit["critical"] and crit["damage"] == 10, crit

    for face in (19, 20):
        t = create("great" + str(face), items={"Greatsword": 1})
        t.act("open", "start", PROFILE + " great-weapon-fighting champion")
        t.act("grip", "equip", "Greatsword")
        fight(t, "Haven")
        result = strike(t, "swing", face, 1, 2, 2, 6, 3, 4)
        assert result["attack"]["critical"] and result["attack"]["damage"] == 18
        assert result["weaponRerolls"] == 2

    t = create("archer", items={"Longbow": 1, "Arrows": 2})
    t.act("open", "start", PROFILE + " archery champion")
    t.act("grip", "equip", "Longbow")
    fight(t, "Haven")
    # Adjacent foe imposes disadvantage. Only the retained face counts.
    assert not strike(t, "first", 19, 18, 1, action="shoot")["attack"]["critical"]
    t.act("again", "action-surge")
    arrow = strike(t, "second", 20, 19, 2, 3, action="shoot")["attack"]
    assert arrow["critical"] and arrow["total"] == 25 and arrow["damage"] == 7

    t = create("pair", items={"Handaxe": 2})
    t.act("open", "start", PROFILE + " two-weapon-fighting champion")
    t.act("main", "equip", "Handaxe")
    t.act("off", "equip-off", "Handaxe")
    fight(t, "Haven")
    strike(t, "first", 1)
    off = strike(t, "second", 19, 3, 4, action="offhand")["offhand"]
    assert off["critical"] and off["damage"] == 10 and off["bonusSpent"]

    # The Defender's archetype never changes an opponent's roll.
    t = create("defender")
    t.act("open", "start", PROFILE + " defense champion")
    fight(t)
    t.act("pass", "end-turn")
    hit = t.act("enemy", "enemy-melee", "--dice", "19", "3")
    assert hit["hpDelta"] == -4

    # Mindfire forces the player's attack during initiative, outside the attack command.
    t = create("confused")
    t.act("open", "start", PROFILE + " champion")
    t.run("npc-add", "watch", "Watch", "Willowbank", "guard")
    with sqlite3.connect(t.save) as db:
        db.execute("INSERT INTO contagion_effect VALUES('cadet','watch',2,4,604800,14,1,3)")
    forced = json.loads(t.run("play-json", "fight", "cadet", "fight", "watch",
                              "--dice", "19", "1", "7", "1", "19", "3", "4"))["details"]["melee"]
    assert forced["critical"] and forced["damage"] == 10

    t = create("reaction")
    t.act("open", "start", PROFILE + " champion")
    fight(t, confused=True)
    event = json.loads(t.run("play-json", "pass", "cadet", "end-turn", "", "--dice", "1", "2", "19", "2", "3"))
    assert "Your opportunity attack critically hits (24) for 8 damage" in event["message"], event
    assert t.state()["archetype"] == "champion"
    print("Champion selection, 18/19/20, Surge, style dice, disadvantage, off-hand and reaction passed.")
