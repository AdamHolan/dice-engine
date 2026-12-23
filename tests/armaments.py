"""F2. Disposable Fighter equipment, workshop precedence and shared combat paths."""
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, BUNDLE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from rehearsal import Rehearsal


def start(name, items=None, strength=16, dex=14, fighter=True):
    t = Rehearsal(BIN, root / (name + ".sqlite"), "cadet")
    world = BUNDLE
    if items is not None:
        data = json.loads((ROOT / "fixtures/independent.odm.workshop").read_text())
        data["treedaleStart"]["items"] = items
        world = root / "custom.odm.workshop"
        world.write_text(json.dumps(data))
    t.run("init", world)
    t.run("actor-add", "cadet", "River", "3", str(strength), str(dex), "14", "10", "12", "8")
    t.act("begin", "start", "fighter athletics perception" if fighter else "")
    return t


def reject(t, action, target):
    t.run("dm", "act", "bad", "cadet", action, target, fail=True)


def fight(t, location="Haven", confused=False):
    t.run("npc-add", "watch", "Watch", location, "guard")
    if confused:
        with sqlite3.connect(t.save) as db:
            db.execute("INSERT INTO contagion_effect VALUES('watch','cadet',2,4,604800,14,1,3)")
    t.act("fight", "fight", "watch", "--dice", "19", "1")


def resolve(t, *faces, action="attack", target="watch"):
    return json.loads(t.run("play-json", "strike", "cadet", action, target, "--dice", *map(str, faces)))


with tempfile.TemporaryDirectory(prefix="fighter-kit-") as tmp:
    root = Path(tmp)
    t = start("default")
    assert t.state()["gear"] == dict(body="Chain Mail", main="Longsword", off="Shield", both=False)
    assert t.state()["self"]["ac"] == 18 and "2 x Handaxe" in t.run("inventory")
    assert t.act("roll", "check", "stealth", "15", "--dice", "19", "2")["roll"] == 2
    reject(t, "equip-off", "Handaxe")
    fight(t, "Willowbank")
    reject(t, "unequip", "Shield")
    hit = resolve(t, 18, 8)["details"]["weapon_attack"]
    assert hit["weapon"] == "Longsword" and hit["attack_total"] == 23 and hit["damage"] == 11

    t = start("burden", strength=12)
    assert "Speed 20 ft." in t.run("load")
    t.act("variant", "encumbrance", "on")
    assert "Speed 10 ft." in t.run("load")
    assert "15 +2" in t.run("check", "cancel", "cadet", "stealth", "10", "--advantage", "--dice", "15")
    assert "10 +2 -5" in t.run("check", "passive", "cadet", "stealth", "10", "--passive")
    t.act("remove", "remove-item", "Shield")
    assert t.state()["gear"]["off"] is None and t.state()["self"]["ac"] == 16

    t = start("empty", {})
    assert not any(t.state()["gear"].values()) and "Chain Mail" not in t.run("inventory")
    t = start("armor", {"Plate":1, "Shield":1, "Studded Leather":1, "Scale Mail":1}, 12, 18)
    assert t.state()["self"]["ac"] == 14
    t.act("shield", "equip", "Shield")
    for name, ac in (("Plate",20), ("Studded Leather",18), ("Scale Mail",18)):
        t.act(name.replace(" ", ""), "equip", name)
        assert t.state()["self"]["ac"] == ac
        assert ("Speed 20 ft." in t.run("load")) == (name == "Plate")
        reject(t, "equip", "Plate")
        t.act("remove-"+name.replace(" ", ""), "unequip", name)
        assert t.state()["self"]["ac"] == 16
    t = start("slow", {"Breastplate":1}, dex=8)
    t.act("wear", "equip", "Breastplate")
    assert t.state()["self"]["ac"] == 13

    t = start("hands", {"Longsword":1, "Shield":1, "Dagger":1, "Greatsword":1})
    t.act("off", "equip-off", "Dagger")
    assert t.dm("look", "self")["gear"]["off"] == "Dagger"
    reject(t, "equip", "Shield")
    reject(t, "equip", "Greatsword")
    reject(t, "equip-two", "Longsword")
    t.act("free", "unequip", "Dagger")
    reject(t, "equip-off", "Longsword")
    reject(t, "equip-two", "Dagger")
    t.act("both", "equip-two", "Longsword")
    assert t.state()["gear"]["both"]
    reject(t, "equip", "Shield")
    reject(t, "equip-off", "Dagger")
    reject(t, "equip", "Dagger")
    fight(t)
    assert resolve(t, 18, 10)["details"]["weapon_attack"]["damage"] == 13

    for trained in (True, False):
        t = start("training"+str(trained), {"Greatsword":1, "Plate":1, "Shield":1}, fighter=trained)
        if not trained:
            reject(t, "equip", "Shield")
            reject(t, "equip", "Plate")
        t.act("ready", "equip", "Greatsword")
        fight(t)
        attack = resolve(t, 20, 1, 2, 3, 4)["details"]["weapon_attack"]
        assert attack["attack_total"] == (25 if trained else 23)
        assert attack["critical"] and attack["raw_damage"] == 13 and attack["damage_type"] == "slashing"

    t = start("finesse", {"Scimitar":1}, dex=18)
    t.act("blade", "equip", "Scimitar")
    fight(t)
    blade = resolve(t, 18, 6)["details"]["weapon_attack"]
    assert blade["attack_total"] == 24 and blade["damage"] == 10

    t = start("bow", {"Longbow":1,"Arrows":2})
    t.act("bow", "equip", "Longbow")
    fight(t)
    t.run("play-json", "bad", "cadet", "shoot", "watch", "--dice", "18", "19", "9", fail=True)
    arrow = resolve(t, 18, 19, 8, action="shoot")["details"]["weapon_attack"]
    assert arrow["weapon"] == "Longbow" and arrow["ammo_spent"] and arrow["damage"] == 10
    assert arrow["attack_total"] == 22 and "1 x Arrows" in t.run("inventory")
    t = start("dry", {"Longbow":1})
    t.act("bow", "equip", "Longbow")
    fight(t)
    reject(t, "shoot", "watch")
    assert resolve(t, 18)["details"]["weapon_attack"]["weapon"] == "Unarmed"

    # Mindfire makes an adjacent enemy walk away without disengaging.
    t = start("reaction")
    fight(t, "Willowbank", True)
    reaction = resolve(t, 1, 2, 18, 8, action="end-turn", target="")
    assert "Your opportunity attack hits (23) for 11 damage" in reaction["message"]

    # The forced strike must use both greatsword dice and slashing resistance.
    t = start("confusion", {"Greatsword":1})
    t.act("ready", "equip", "Greatsword")
    t.run("npc-add", "watch", "Watch", "Haven", "guard")
    t.run("npc-defense", "watch", "slashing", "resistance")
    with sqlite3.connect(t.save) as db:
        db.execute("INSERT INTO contagion_effect VALUES('cadet','watch',2,4,604800,14,1,3)")
    forced = resolve(t, 19, 1, 7, 1, 18, 6, 5, action="fight")["details"]["melee"]
    assert forced["attack_total"] == 23 and forced["damage"] == 7

    t = start("timber")
    draft = json.loads((ROOT / "fixtures/millrace.json").read_text())
    draft["layout"]["entrances"][0]["x"] = 7
    path = root / "timber.json"
    path.write_text(json.dumps(draft))
    t.run("scene-prepare", path)
    t.act("road", "move", "South Road")
    fight(t, "South Road")
    t.act("approach", "step", "8,4")
    event, = resolve(t, 19, 8, target="prop:timber")["details"]["events"]
    assert event["damage_type"] == "slashing" and event["hp"] == 7
    print("Fighter equipment, hands, AC, training, weapons, ammunition, reaction and object damage passed.")

    if "--profiles" in sys.argv:
        # An independent expectation for every supported default grip.
        groups = [
            (4, "Club,Dagger,Light Hammer,Sickle"),
            (6, "Handaxe,Javelin,Mace,Quarterstaff,Spear,Scimitar,Shortsword,Trident,Shortbow"),
            (8, "Greatclub,Battleaxe,Flail,Longsword,Morningstar,Rapier,War Pick,Warhammer,Longbow"),
            (12, "Greataxe"), (6, "Greatsword,Maul"),
        ]
        for sides, names in groups:
            for name in names.split(","):
                t = start(name, {name:1, "Arrows":1})
                t.act("ready", "equip", name)
                fight(t)
                bow = name.endswith("bow")
                count = 2 if name in ("Greatsword", "Maul") else 1
                faces = ([18, 18] if bow else [18]) + [sides] * count
                result = resolve(t, *faces, action="shoot" if bow else "attack")
                attack = result["details"]["weapon_attack"]
                assert attack["weapon"] == name and attack["raw_damage"] == sides * count + (2 if bow else 3)
                assert result["rolls"][-1]["sides"] == sides
        armor = {"Padded":15, "Leather":15, "Studded Leather":16, "Hide":14, "Chain Shirt":15,
                 "Scale Mail":16, "Breastplate":16, "Half Plate":17, "Ring Mail":14, "Chain Mail":16,
                 "Splint":17, "Plate":18}
        for name, ac in armor.items():
            t = start(name, {name:1, "Shield":1}, dex=18)
            if name != "Leather":
                t.act("wear", "equip", name)
            assert t.state()["self"]["ac"] == ac, name
            t.act("shield", "equip", "Shield")
            assert t.state()["self"]["ac"] == ac + 2, name
        print("All 25 weapon profiles and 12 armor profiles with and without shields passed.")
