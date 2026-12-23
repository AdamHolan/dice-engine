"""F3. Style choices and combat timing on process-isolated workshop saves."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from rehearsal import Rehearsal


def reject(t, action, target):
    t.run("dm", "act", "invalid", "hero", action, target, fail=True)


def start(style, items, strength=16):
    world = json.loads((ROOT / "fixtures/independent.odm.workshop").read_text())
    world["treedaleStart"]["items"] = items
    path = root / "style.odm.workshop"
    path.write_text(json.dumps(world))
    t = Rehearsal(BIN, root / f"{len(list(root.glob('*.sqlite')))}.sqlite", "hero")
    t.run("init", path)
    t.run("actor-add", "hero", "River", "1", str(strength), "14", "14", "10", "12", "8")
    if style:
        profile = "fighter athletics history "
        for invalid in ("foo", "archery defense", "defense defense", "none", " archery"):
            reject(t, "start", profile + invalid)
        t.act("begin", "start", profile + style)
        assert t.state()["style"] == t.dm("look", "self")["style"] == style
        assert json.loads(t.run("look-json"))["character"]["style"] == style
        assert style in t.run("actor", "hero")
    else:
        t.act("begin", "start")
    return t


def fight(t, weapon, grip="equip"):
    t.act("ready", grip, weapon)
    t.run("npc-add", "watch", "Watch", "Haven", "guard")
    t.act("fight", "fight", "watch", "--dice", "19", "1")


def strike(t, *faces, action="attack"):
    return t.act("strike", action, "watch", "--dice", *map(str, faces))


def guard(distance=1, *, mage=False, shield=True):
    t = start("protection", {"Shield":1})
    if shield:
        t.act("shield", "equip", "Shield")
    for name in ("watch", "friend"):
        t.run("npc-add", name, name, "Haven", "archmage" if mage and name == "watch" else "guard")
    t.run("npc-side", "friend", "party")
    t.act("fight", "fight", "watch,friend", "--dice", "1", "19", "10")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET x=?,y=4 WHERE npc_id='friend'", (3+distance,))
        db.execute("UPDATE encounter_fighter SET x=?,y=4 WHERE npc_id='watch'", (4+distance,))
    return t


with tempfile.TemporaryDirectory(prefix="styles-") as folder:
    root = Path(folder)
    t = start("archery", {"Longbow":1, "Arrows":2})
    fight(t, "Longbow")
    arrow = strike(t, 10, 14, 6, action="shoot")
    assert arrow["attack"]["total"] == 16 and arrow["attack"]["damage"] == 8
    assert arrow["items"] == [["Arrows", -1]]

    t = start("defense", {"Chain Mail":1, "Shield":1})
    t.act("shield", "equip", "Shield")
    assert t.state()["self"]["ac"] == 14
    t.act("wear", "equip", "Chain Mail")
    assert t.state()["self"]["ac"] == 19
    t.act("remove", "unequip", "Chain Mail")
    assert t.state()["self"]["ac"] == 14

    t = start("dueling", {"Shield":1, "Longsword":1})
    t.act("shield", "equip", "Shield")
    fight(t, "Longsword")
    reject(t, "dual-attack", "watch")
    hit = strike(t, 18, 5)["attack"]
    assert hit["total"] == 23 and hit["damage"] == 10
    t = start("dueling", {"Longsword":1})
    fight(t, "Longsword", "equip-two")
    assert strike(t, 18, 5)["attack"]["damage"] == 8

    t = start("great-weapon-fighting", {"Greatsword":1})
    fight(t, "Greatsword")
    t.run("dm", "act", "short", "hero", "attack", "watch", "--dice", "18", "1", "3", fail=True)
    crit = strike(t, 20, 1, 2, 2, 6, 3, 4)
    assert crit["attack"]["critical"] and crit["attack"]["damage"] == 18 and crit["weaponRerolls"] == 2
    for grip, faces in (("equip", (18, 1)), ("equip-two", (18, 1, 10))):
        t = start("great-weapon-fighting", {"Longsword":1})
        fight(t, "Longsword", grip)
        assert strike(t, *faces)["attack"]["damage"] == faces[-1] + 3

    # A standard attack never volunteers the bonus strike. A second attack
    # cannot spend a missing bonus or survive a failed second roll.
    t = start("two-weapon-fighting", {"Handaxe":2, "Dagger":1, "Shield":1})
    t.act("main", "equip", "Handaxe")
    t.act("off", "equip-off", "Handaxe")
    assert t.state()["gear"]["off"] == "Handaxe"
    for action, name in (("equip", "Shield"), ("equip", "Dagger"), ("equip-off", "Dagger")):
        reject(t, action, name)
    t.act("free", "unequip", "Handaxe")
    assert not any(t.state()["gear"].values())
    t.act("main2", "equip", "Handaxe")
    t.act("off2", "equip-off", "Handaxe")
    t.act("drop", "remove-item", "Handaxe")
    assert t.state()["gear"] == dict(body=None, main="Handaxe", off=None, both=False)
    reject(t, "equip-off", "Handaxe")
    t.act("drop2", "remove-item", "Handaxe")
    assert t.state()["gear"]["main"] is None

    t = start("two-weapon-fighting", {"Handaxe":2})
    t.act("main", "equip", "Handaxe")
    fight(t, "Handaxe", "equip-off")
    reject(t, "dual-attack", "4,4")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET bonus=2 WHERE seat=0")
    reject(t, "dual-attack", "watch")
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET bonus=1 WHERE seat=0")
    t.run("dm", "act", "bad", "hero", "dual-attack", "watch", "--dice", "18", "3", "18", "7", fail=True)
    combo = strike(t, 18, 3, 18, 5, action="dual-attack")
    assert combo["attack"]["damage"] == 6 and combo["offhand"]["damage"] == 8
    assert combo["offhand"]["bonusSpent"] and not combo["combat"]

    for style, strength, expected in (("dueling",16,4), (None,16,4), (None,8,3)):
        t = start(style, {"Handaxe":1, "Dagger":1}, strength)
        t.act("off", "equip-off", "Handaxe")
        fight(t, "Dagger")
        pair = strike(t, 18, 1, 18, 4, action="dual-attack")
        assert pair["attack"]["damage"] == (4 if strength == 16 else 3)
        assert pair["offhand"]["damage"] == expected and pair["next"] == "remaining options or end-turn"
        reject(t, "dual-attack", "watch")

    t = start("two-weapon-fighting", {"Handaxe":2})
    t.act("main", "equip", "Handaxe")
    fight(t, "Handaxe", "equip-off")
    assert "offhand" not in strike(t, 20, 6, 6, action="dual-attack")

    t = guard()
    receipt = t.act("defend", "enemy-melee", "--protect friend", "--dice", "19", "2")
    assert receipt["protection"] and "HP 11/11" in t.run("npc", "friend")
    assert not next(a for a in receipt["visible"] if a["name"] == "self")["reaction"]
    reject(t, "enemy-melee", "--protect watch")

    for mode in ("out-of-reach", "blind", "decline"):
        t = guard(2 if mode == "out-of-reach" else 1)
        if mode == "blind":
            with sqlite3.connect(t.save) as db:
                db.execute("INSERT INTO contagion_effect VALUES('hero','watch',2,1,604800,14,1,3)")
        target = "friend" if mode == "decline" else "--protect friend"
        receipt = t.act("strike", "enemy-melee", target, "--dice", "19", "3")
        assert "protection" not in receipt and "HP 7/11" in t.run("npc", "friend")
        assert next(a for a in receipt["visible"] if a["name"] == "self")["reaction"]

    t = guard(shield=False)
    reject(t, "enemy-melee", "--protect friend")
    t = guard(mage=True)
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET x=8 WHERE npc_id='watch'")
    ray = t.act("ray", "npc-cast", "--protect ray-of-frost npc:friend", "--dice", "19", "1")
    assert ray["protection"] and "HP 11/11" in t.run("npc", "friend")

    # The target must be someone else. On the following player turn the
    # Fighter can still spend the reaction on a different trigger.
    t = guard()
    with sqlite3.connect(t.save) as db:
        db.execute("UPDATE encounter_fighter SET x=4,y=5 WHERE npc_id='watch'")
    own = t.act("self", "enemy-melee", "--protect player:hero", "--dice", "1")
    assert "protection" not in own and next(a for a in own["visible"] if a["name"] == "self")["reaction"]

    # Opportunity attacks also use the chosen grip and damage modifiers.
    t = start("dueling", {"Longsword":1})
    t.act("blade", "equip", "Longsword")
    t.run("npc-add", "watch", "Watch", "Haven", "guard")
    with sqlite3.connect(t.save) as db:
        db.execute("INSERT INTO contagion_effect VALUES('watch','hero',2,4,604800,14,1,3)")
    t.act("fight", "fight", "watch", "--dice", "19", "1")
    result = t.run("play-json", "run", "hero", "end-turn", "", "--dice", "1", "2", "18", "4")
    assert "opportunity attack hits (23) for 9 damage" in json.loads(result)["message"]

    print("Six Fighting Styles, paired stacks, reaction limits, bonus cost, rollback and replay passed.")
