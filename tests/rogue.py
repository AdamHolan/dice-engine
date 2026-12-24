"""Fresh CLI processes, synthetic campaigns and a structural v59 migration."""
import json
from pathlib import Path
import sqlite3
import tempfile

from smoke import BUNDLE, run

BUILD = Path(__file__).resolve().parents[1] / "data" / "rogue.json"
SCORES = ("8", "16", "14", "12", "10", "16")
CHOICES = ("--rogue", "--half-elf", "--middle-ring", "expert:deception", "expert:sleight-of-hand",
           "acrobatics", "stealth", "investigation", "perception", "insight", "persuasion")


def act(save, key, action, target="", *faces, fail=False):
    dice = ("--dice", *map(str, faces)) if faces else ()
    result = run("play" if fail else "play-json", save, key, "masked", action, target, *dice, fail=fail)
    return result if fail else json.loads(result)


def look(save):
    return json.loads(run("look-json", save))


def start(save, choices=CHOICES):
    run("init", save, BUNDLE)
    if choices == CHOICES:
        run("actor-build", save, "masked", BUILD)
    else:
        run("actor-add", save, "masked", "Rowan", "1", *SCORES, *choices)
    act(save, "arrival", "start")


def sheet(save):
    run("init", save, BUNDLE)
    for invalid in [("expert:deception",), (*CHOICES, "expert:stealth")]:
        assert "Expertise" in run("actor-add", save, "masked", "Rowan", "1", *SCORES, *invalid, fail=True)
    profile = json.loads(BUILD.read_text())
    source = save.parent / "build.json"
    for invalid in ({"point_buy":[15]*6}, {"ancestry_bonuses":["dex","dex"]},
                    {"expertise":["stealth","nature"]}, {"ancestry_skills":["insight","stealth"]},
                    {"inventory":{"Quiver":-1}}, {"level":2}, {"class_skills":["arcana"]*4}):
        source.write_text(json.dumps(profile | invalid))
        run("actor-build", save, "masked", source, fail=True)
    source.write_text(json.dumps(profile))
    run("actor-build", save, "masked", source)
    source.unlink()  # The actor and pack must already be durable.
    assert "caster" in act(save, "arrival", "start", "caster", fail=True)
    act(save, "arrival", "start")
    assert act(save, "arrival", "start")["replayed"]
    c = look(save)["character"]
    assert (c["class"], c["species"], c["background"]) == ("rogue", "half-elf", "middle-ring-urchin")
    assert [a["score"] for a in c["abilities"].values()] == list(map(int, SCORES))
    assert [a["save"] for a in c["abilities"].values()] == [-1, 5, 2, 3, 0, 3]
    assert {k:v["modifier"] for k,v in c["skills"].items() if v["proficient"]} == {
        "deception":7, "sleight-of-hand":7, "acrobatics":5, "stealth":5,
        "investigation":3, "perception":2, "persuasion":5, "insight":2}
    assert {k for k,v in c["skills"].items() if v["expertise"]} == {"deception","sleight-of-hand"}
    assert c["name"] == "Rowan" and c["initiative_modifier"] == 3 and c["proficiency_bonus"] == 2
    assert c["thieves_cant"] and c["false_identity"] and c["sneak_attack_d6"] == 1
    assert c["languages"] == ["human","elven","dwarven"]
    assert c["tool_proficiencies"] == ["thieves","disguise","forgery"]
    assert c["fey_ancestry"] and c["darkvision_feet"] == 60 and c["passive_perception"] == 12
    assert c["max_hp"] == look(save)["hp"] == 10 and c["armor_class"] == 14 and c["copper"] == 1274
    assert c["hit_dice"] == 1 and c["hit_die"] == 8
    assert "Speed 30 ft" in run("load", save) and "unknown weight" not in run("load", save)
    inventory = run("inventory", save)
    assert "Leather [equipped]" in inventory and "Quarterstaff" not in inventory
    with sqlite3.connect(save) as db:
        expected = {k:1 for k in ["Leather", "Shortbow", "Rapier", "Quiver", "Disguise Kit", "Black Hair Dye",
                    "Thieves' Tools", "Mirror, Steel", "Identity Papers", "Pouch", "Backpack", "Bedroll",
                    "Mess Kit", "Tinderbox", "Waterskin", "Rope, Hempen (50 feet)", "Traveler's Clothes",
                    "Forest-green Cloak"]}
        expected.update({"Dagger":2, "Torch":5, "Rations (1 day)":5, "Arrows":20})
        assert dict(db.execute("SELECT name,quantity FROM inventory")) == expected
    act(save, "off", "unequip", "Leather")
    assert look(save)["character"]["armor_class"] == 13
    act(save, "on", "equip", "Leather")
    assert look(save)["character"] == c
    for skill in ("deception", "sleight-of-hand"):
        run("check", save, skill, "masked", skill, "17", "--dice", "10")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT modifier,total FROM check_event").fetchall() == [(7,17)] * 2
        db.execute("UPDATE play_state SET hp=1")
    act(save, "rest", "short-rest", "1", 8)
    assert look(save)["hp"] == 10 and look(save)["character"]["hit_dice"] == 0
    act(save, "night", "long-rest")
    assert look(save)["character"] == c
    assert act(save,"charm","save","wis 14 charm",1,14)["details"]["save"]["success"]
    assert act(save,"sleep","save","wis 18 magical-sleep")["details"]["save"]["immune"]
    assert act(save,"mind","save","int 13",10)["details"]["save"]["total"] == 13
    for tag in ("disguise","thieves"):
        assert act(save,tag,"tool-check","dex 15 "+tag,10)["details"]["tool_check"]["modifier"] == 5
    assert "Forgery Kit" in act(save,"absent","tool-check","int 10 forgery",10,fail=True)


def fight(save, ally=False, choices=CHOICES):
    start(save, choices)
    run("npc-add",save,"guard","Guard","Willowbank","guard")
    if ally:
        run("npc-add",save,"friend","Friend","Willowbank","guard")
        run("npc-side",save,"friend","party")
        act(save,"fight","fight","guard,friend",19,9,1)
    else:
        act(save,"fight","fight","guard",19,9)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=seat+3,y=4")


def combat(folder):
    s = folder/"solo"
    fight(s)
    hit = act(s,"plain","attack","guard",18,7)["details"]
    assert hit["weapon_attack"]["weapon"] == "Rapier" and "sneak_attack" not in hit
    assert hit["weapon_attack"]["raw_damage"] == 10 and hit["weapon_attack"]["attack_total"] == 23
    s = folder/"ally"
    fight(s,True)
    assert "Missing" in act(s,"strike","attack","guard",18,1,fail=True)
    hit = act(s,"strike","attack","guard",18,1,2)["details"]
    assert hit["sneak_attack"]["damage"] == 2 and hit["weapon_attack"]["damage"] == 6
    replay = act(s,"strike","attack","guard",18,1,2)
    assert replay["replayed"] and replay["details"] == hit
    s = folder/"ranged"
    fight(s, True, ("--rogue","expert:investigation"))
    with sqlite3.connect(s) as db:
        db.execute("UPDATE encounter_fighter SET x=x+4 WHERE seat>0")
    hit = act(s,"bow","shoot","guard",20,1,2,3,4)["details"]
    assert hit["sneak_attack"]["damage"] == 7 and hit["weapon_attack"]["raw_damage"] == 13
    assert "19 x Arrows" in run("inventory",s)
    s = folder/"disadvantage"
    fight(s,True)
    hit = act(s,"bow","shoot","guard",18,19,2)["details"]
    assert "sneak_attack" not in hit and hit["weapon_attack"]["damage"] == 5
    s = folder/"advantage"
    fight(s)
    with sqlite3.connect(s) as db:
        db.execute("UPDATE encounter_fighter SET prone=1 WHERE seat=1")
    hit = act(s,"prone","attack","guard",1,18,2,4)["details"]
    assert hit["sneak_attack"]["damage"] == 4 and hit["weapon_attack"]["damage"] == 9
    s = folder/"miss"
    fight(s,True)
    miss = act(s,"miss","attack","guard",1)
    assert len(miss["rolls"]) == 1 and "sneak_attack" not in miss["details"]
    s = folder/"other"
    run("init",s,BUNDLE)
    template = json.loads(BUILD.read_text())
    template.update(name="Rill", ancestry_bonuses=["str","int"], expertise=["insight","acrobatics"],
                    copper=75, inventory={"Dagger":1})
    other = folder/"rill.json"
    other.write_text(json.dumps(template))
    run("actor-build",s,"masked",other)
    act(s,"arrival","start")
    c = look(s)["character"]
    assert c["name"] == "Rill" and c["armor_class"] == 12 and c["max_hp"] == 9 and c["copper"] == 75
    assert c["skills"]["insight"]["modifier"] == 4 and c["skills"]["deception"]["modifier"] == 5
    run("npc-add",s,"guard","Guard","Willowbank","guard")
    act(s,"fight","fight","guard",19,1)
    hit = act(s,"strike","attack","guard",18,4)["details"]["weapon_attack"]
    assert hit["weapon"] == "Dagger" and hit["raw_damage"] == 6
    s = folder/"spell"
    start(s)
    run("npc-add",s,"mage","Wizard","Willowbank","archmage")
    act(s,"fight","fight","mage",1,19)
    saved = act(s,"spell","enemy-cast","sacred-flame",12)["details"]
    assert saved["spell_save"]["saved"] and look(s)["hp"] == 10


def other_contexts(folder):
    s = folder/"market"
    start(s)
    for place in ("South Road", "Treedale South Gate", "Gate Market"):
        act(s, place.split()[0], "move", place)
    assert "17 against" in act(s,"bargain","haggle","nell deception",10)["message"]
    s = folder/"vision"
    start(s, ("--half-elf",))
    run("scene-prepare",s,BUILD.parents[1]/"fixtures"/"washhouse.json")
    act(s,"move","move","Willowbank Cookhouse")
    act(s,"dark","douse-prop","candle")
    scene = look(s)["scene"]
    assert not scene["lit"] and "mark" in [p["id"] for p in scene["objects"]]
    act(s,"read","examine-prop","mark")
    act(s,"change","species","none")
    assert "mark" not in [p["id"] for p in look(s)["scene"]["objects"]]
    assert act(s,"sleep","save","wis 15 magical-sleep",1)["details"]["save"]["success"] is False
    s = folder/"reduced"
    fight(s,True)
    run("npc-defense",s,"guard","piercing","resistance")
    hit = act(s,"strike","attack","guard",18,2,3)["details"]
    assert hit["weapon_attack"]["raw_damage"] == 8 and hit["weapon_attack"]["damage"] == 4
    s = folder/"spent"
    fight(s,True)
    with sqlite3.connect(s) as db:
        db.execute("UPDATE encounter SET sneak_used=1")
    hit = act(s,"spent","attack","guard",18,2)["details"]
    assert "sneak_attack" not in hit and hit["weapon_attack"]["damage"] == 5
    with sqlite3.connect(s) as db:
        assert db.execute("SELECT sneak_used FROM encounter").fetchone() == (0,)


def migration(s):
    start(s, ("perception",))
    act(s,"species","species","centaur")
    run("npc-add",s,"guard","Guard","Willowbank","guard")
    before = act(s,"fight","fight","guard",19,9)
    with sqlite3.connect(s) as db:
        db.executescript("""
            DROP TABLE starting_pack;
            ALTER TABLE encounter DROP COLUMN sneak_used;
            ALTER TABLE actor DROP COLUMN expertise;
            ALTER TABLE actor DROP COLUMN class_id;
            ALTER TABLE actor DROP COLUMN background;
            ALTER TABLE actor DROP COLUMN species;
            ALTER TABLE actor ADD species INTEGER NOT NULL DEFAULT 0 CHECK(species BETWEEN 0 AND 5);
            UPDATE actor SET species=5;
            PRAGMA user_version=59;
        """)
    c = look(s)["character"]
    assert c["species"] == "centaur" and c["hit_die"] == 6 and c["class"] == "unset"
    assert c["abilities"]["dex"]["save"] == 3 and c["skills"]["perception"]["modifier"] == 2
    replay = act(s,"fight","fight","guard",19,9)
    assert replay["replayed"] and replay["details"] == before["details"]
    assert len(list(s.parent.glob(s.name+".v59-backup.*"))) == 1
    with sqlite3.connect(s) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert not db.execute("PRAGMA foreign_key_check").fetchall()
    run("actor-build",s,"newcomer",BUILD)
    act(s,"pass","end-turn")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as d:
        folder = Path(d)
        sheet(folder/"sheet")
        combat(folder)
        other_contexts(folder)
        migration(folder/"legacy")
    print("Level-one character and combat checks passed.")
