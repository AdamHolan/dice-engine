"""Prep, prop identity, and environmental rules through the normal entry points."""

import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

from actor_effects import caster
from clouds import position
from smoke import run
from spell_slots import start_caster
from conditions import actor_view
from willowbank import play, remove_scene_map_schema, start


FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"
MILL = FIXTURES / "millrace.json"
WASH = FIXTURES / "washhouse.json"
HOOK = FIXTURES / "millrace-hook-detail.json"


def scene(save):
    return json.loads(run("look-json", save))["scene"]


def assert_prop_candidate(event, result_index):
    target = event["target_ref"]
    assert target["kind"] == "prop" and target["scene"] and target["id"] == event["object"]
    assert event["candidates"] == [
        {"target": target, "decision": "selected", "result_index": result_index},
    ]


def props(save):
    return {prop["id"]: prop for prop in scene(save)["objects"]}


def act(save, turn, operation, prop, *dice):
    manual = ("--dice", *map(str, dice)) if dice else ()
    return json.loads(run("play-json", save, turn, "worker", operation, prop, *manual))


def clone_save(save, suffix):
    copy = save.with_name(save.stem + suffix + save.suffix)
    with sqlite3.connect(save) as source, sqlite3.connect(copy) as destination:
        source.backup(destination)
    return copy


def compare_scene_command(save, copy, original, repeated):
    assert repeated["rolls"] == original["rolls"]
    assert repeated["details"] == original["details"]
    assert run("look-json", save) == run("look-json", copy)
    with sqlite3.connect(save) as first, sqlite3.connect(copy) as second:
        for query in (
            "SELECT location,prop,hp FROM scene_prop_damage ORDER BY location,prop",
            "SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence",
        ):
            assert first.execute(query).fetchall() == second.execute(query).fetchall()


def draft(folder, name, location, objects):
    path = folder / (name + ".json")
    path.write_text(json.dumps({
        "location": location, "description": "An old washhouse off the yard.",
        "ambient_light": False, "objects": objects,
    }))
    return path


def millrace(save, folder):
    start(save, strength="8")
    run("scene-prepare", save, MILL)
    assert json.loads(run("scene-draft", save, "south-road-millrace")) == json.loads(MILL.read_text())
    play(save, "road", "move", "South Road")
    assert scene(save)["id"] == "south-road-millrace" and scene(save)["revision"] == 1
    assert scene(save)["area"] == "covered-walk" and scene(save)["terrain"][2][10] == "#"
    assert not props(save)["sluice"]["reachable"]
    assert "Approach side-channel" in play(save, "distant", "open-water", "sluice", fail=True)
    assert "not accessible" in play(save, "blocked-steps", "approach", "side-channel", fail=True)
    assert "already prepared or has been visited" in run("scene-prepare", save, MILL, fail=True)
    assert "blocks that way" in play(save, "blocked", "move", "Treedale South Gate", fail=True)
    assert not props(save)["hook"]["realized"]
    before = scene(save)
    absent = act(save, "wedge", "examine-prop", "wedge")
    assert "see no object" in absent["message"] and absent["details"]["events"] == []
    assert scene(save) == before
    assert "block and tackle" in act(save, "spot-hook", "examine-prop", "hook")["message"]
    assert not props(save)["hook"]["realized"]
    for name, obj in [("wedge", {"id": "wedge", "weight_lb": 1}),
                      ("changed", {"id": "hook", "material": "wood", "leverage": 4})]:
        attempt = draft(folder, name, "South Road", [obj])
        assert "Only a mentioned object" in run("scene-detail", save, attempt, fail=True)
    assert scene(save) == before
    run("scene-detail", save, HOOK)
    assert props(save)["hook"]["realized"] and props(save)["hook"]["anchor"]
    assert "up to 240.00 lb" in play(save, "heavy", "shift-prop", "timber", fail=True)
    failed = act(save, "miss", "haul-prop", "timber|hook", 5)
    assert failed["details"]["check"] == {"skill": "athletics", "total": 4, "dc": 12}
    assert not props(save)["timber"]["moved"]
    assert "Willowbank" in play(save, "back", "move", "Willowbank")
    assert "South Road" in play(save, "return", "move", "South Road")
    assert props(save)["hook"]["anchor"]
    moved = act(save, "haul", "haul-prop", "timber|hook 9,3", 15)
    moved_event, = moved["details"]["events"]
    assert moved_event["type"] == "object-moved" and moved_event["from"] == [9, 4] and moved_event["to"] == [9, 3]
    assert_prop_candidate(moved_event, 0)
    assert act(save, "haul", "haul-prop", "timber|hook 9,3", 15)["replayed"]
    assert props(save)["timber"]["moved"]
    assert "gauge" in props(save)
    reached = act(save, "steps", "approach", "side-channel")
    assert reached["details"]["events"] == [{"type": "area-entered", "area": "side-channel"}]
    assert scene(save)["area"] == "side-channel" and props(save)["sluice"]["reachable"]
    assert "area with that exit" in play(save, "wrong-area", "move", "Treedale South Gate", fail=True)
    water = act(save, "open", "open-water", "sluice")
    assert [e["type"] for e in water["details"]["events"]] == ["water-opened", "object-wet", "light-extinguished"]
    assert props(save)["lamp"]["wet"] and not scene(save)["lit"] and "gauge" not in props(save)
    play(save, "back-to-walk", "approach", "covered-walk")
    assert "Treedale South Gate" in play(save, "through", "move", "Treedale South Gate")
    play(save, "return-from-gate", "move", "South Road")
    assert scene(save)["area"] == "covered-walk"
    assert props(save)["timber"]["moved"] and props(save)["lamp"]["wet"]
    assert json.loads(run("scene-draft", save, "South Road")) == json.loads(MILL.read_text())


def second_location(save, folder):
    caster(save)
    run("scene-prepare", save, MILL)
    run("scene-prepare", save, WASH)
    saved = json.loads(run("scene-draft", save, "Willowbank Cookhouse"))
    assert saved == json.loads(WASH.read_text())
    play(save, "kitchen", "move", "Willowbank Cookhouse")
    assert scene(save)["area"] == "wash-floor" and not scene(save)["tactical"]
    assert not props(save)["cabinet"]["realized"]
    assert "not accessible" in play(save, "blocked-store", "approach", "linen-store", fail=True)
    move = act(save, "shift", "shift-prop", "cabinet")
    assert [e["type"] for e in move["details"]["events"]] == ["object-realized", "object-moved"]
    assert_prop_candidate(move["details"]["events"][1], 1)
    assert "mark" in props(save)
    douse = act(save, "douse", "douse-prop", "candle")
    doused, = douse["details"]["events"]
    assert doused["type"] == "light-extinguished" and doused["object"] == "candle"
    assert_prop_candidate(doused, 0)
    assert "mark" not in props(save)
    water = act(save, "valve", "open-water", "valve")
    assert [e["type"] for e in water["details"]["events"]] == ["water-opened", "object-wet"]
    act(save, "store", "approach", "linen-store")
    assert scene(save)["area"] == "linen-store" and not props(save)["valve"]["reachable"]
    act(save, "return-to-wash", "approach", "wash-floor")
    play(save, "village", "move", "Willowbank")
    play(save, "road", "move", "South Road")
    assert "stays in place" in play(save, "plain", "shift-prop", "timber", "--dice", "1")
    play(save, "grow", "cast", "enlarge-reduce enlarge")
    move = act(save, "bigger", "shift-prop", "timber", 2, 17)
    moved_event, = move["details"]["events"]
    assert moved_event["type"] == "object-moved" and moved_event["from"] == [9, 4] and moved_event["to"] == [9, 3]
    assert_prop_candidate(moved_event, 0)
    assert not props(save)["hook"]["realized"]


def validation(save, folder):
    start(save)
    missing = draft(folder, "missing-target", "Willowbank Cookhouse", [
        {"id": "control", "name": "Control", "description": "Opens a tiny valve.", "water_target": "absent"},
    ])
    assert "FOREIGN KEY" in run("scene-prepare", save, missing, fail=True)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM scene").fetchone() == (0,)
    for case, mutate, reason in [
        ("revision", lambda doc: doc.update(schema_version=2), "Invalid mapped scene"),
        ("unknown-field", lambda doc: doc["layout"]["placements"][0].update(square=15), "unsupported or duplicate field"),
        ("overlap", lambda doc: doc["layout"]["areas"][1].update(x=2), "Map areas overlap"),
        ("reference", lambda doc: doc["layout"]["links"][0].update(to="unplaced"), "FOREIGN KEY"),
        ("placement", lambda doc: doc["layout"]["placements"][0].update(x=14, y=4), "Placements must lie"),
        ("route", lambda doc: doc["layout"]["entrances"].pop(), "one entrance"),
        ("wall", lambda doc: doc["layout"]["tactical"]["features"][0].update(x=1, y=4), "entrances must be open"),
        ("passage", lambda doc: doc["layout"]["links"].append({"from": "covered-walk", "to": "inspection-nook"}),
         "links need connected open squares"),
    ]:
        document = json.loads(MILL.read_text())
        mutate(document)
        path = folder / f"{case}.json"
        path.write_text(json.dumps(document))
        assert reason in run("scene-prepare", save, path, fail=True), case
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT count(*) FROM scene").fetchone() == (0,)
            assert db.execute("SELECT count(*) FROM scene_map").fetchone() == (0,)
    play(save, "seen", "move", "Willowbank Cookhouse")
    play(save, "return", "move", "Willowbank")
    valid = draft(folder, "late", "Willowbank Cookhouse", [])
    assert "already prepared or has been visited" in run("scene-prepare", save, valid, fail=True)


def tactical(save):
    start(save)
    run("scene-prepare", save, MILL)
    play(save, "road", "move", "South Road")
    assert scene(save)["terrain"][3][8] == "o"
    assert "pinned" in run("terrain", save, "South Road", "9", "5", "wall", fail=True)
    run("npc-add", save, "watch", "Watch Officer", "South Road", "guard")
    play(save, "start-fight", "fight", "watch", "--dice", "18", "2")
    view = json.loads(run("look-json", save))
    player = next(actor for actor in view["actors"] if actor["kind"] == "player")
    assert (player["x"], player["y"]) == (1, 4)
    assert view["scene"]["terrain"][4][7] == "o"
    assert "Exit to Treedale South Gate (8,4)" in run("look", save)
    assert "blocks that way" in play(save, "south-blocked", "withdraw", "Treedale South Gate", fail=True)
    assert "occupied or beyond" in play(save, "outside", "step", "1,2", fail=True)
    assert "withdraw to Willowbank" in play(save, "retreat", "withdraw", "Willowbank")


def tactical_passage(save, folder):
    start(save)
    prepared = json.loads(MILL.read_text())
    prepared["layout"]["entrances"][0]["x"] = 7
    path = folder / "near-passage.json"
    path.write_text(json.dumps(prepared))
    run("scene-prepare", save, path)
    play(save, "road", "move", "South Road")
    run("npc-add", save, "watch", "Watch Officer", "South Road", "guard")
    play(save, "start-fight", "fight", "watch", "--dice", "18", "2")
    assert "occupied or beyond" in play(save, "closed-link", "step", "11,4", fail=True)
    assert "withdraw to Willowbank" in play(save, "retreat", "withdraw", "Willowbank")
    play(save, "return", "move", "South Road")
    assert "open adjacent square" in play(save, "blocked-square", "shift-prop", "timber 8,4", fail=True)
    assert "open adjacent square" in play(save, "far-square", "shift-prop", "timber 7,4", fail=True)
    assert props(save)["timber"]["x"] == 9 and props(save)["timber"]["y"] == 4
    act(save, "clear-link", "shift-prop", "timber 9,5", 18)
    assert (props(save)["timber"]["x"], props(save)["timber"]["y"]) == (9, 5)
    assert scene(save)["terrain"][3][8] == "." and scene(save)["terrain"][4][8] == "o"
    act(save, "block-link", "shift-prop", "timber 9,4", 18)
    assert "not accessible" in play(save, "closed-again", "approach", "side-channel", fail=True)
    act(save, "clear-again", "shift-prop", "timber 9,5", 18)
    play(save, "rematch", "fight", "watch", "--dice", "18", "2")
    assert "occupied or beyond" in play(save, "occupied-by-timber", "step", "9,5", fail=True)
    play(save, "old-timber-square", "step", "9,4")
    play(save, "cross-link", "step", "11,4")
    assert scene(save)["area"] == "side-channel"


def migrated_shifted_timber(save):
    start(save)
    run("scene-prepare", save, MILL)
    play(save, "road", "move", "South Road")
    act(save, "old-shift", "shift-prop", "timber", 18)
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE scene_prop_position; PRAGMA user_version=43;")
    prop = props(save)["timber"]
    assert prop["moved"] and (prop["x"], prop["y"]) == (0, 0)
    assert scene(save)["terrain"][3][8] == "."
    act(save, "cross", "approach", "side-channel")
    act(save, "return", "approach", "covered-walk")
    moved = act(save, "place", "shift-prop", "timber 9,5", 18)
    moved_event, = moved["details"]["events"]
    assert moved_event["type"] == "object-moved" and moved_event["from"] is None and moved_event["to"] == [9, 5]
    assert_prop_candidate(moved_event, 0)
    assert (props(save)["timber"]["x"], props(save)["timber"]["y"]) == (9, 5)


def prepare_timber_attack(save, folder):
    start_caster(save, 5)
    prepared = json.loads(MILL.read_text())
    prepared["layout"]["entrances"][0]["x"] = 7
    path = folder / "damage-passage.json"
    path.write_text(json.dumps(prepared))
    run("scene-prepare", save, path)
    play(save, "road", "move", "South Road")


def mocked_prop_attacks(save, folder):
    prepare_timber_attack(save, folder)
    run("npc-add", save, "mage", "Mage", "South Road", "archmage", "99", "0", "0")
    act(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 4, 4)
    act(save, "mock", "enemy-cast", "vicious-mockery", 1, 1, 1, 1, 1)
    act(save, "approach", "step", "8,4")
    # No adjacent enemy or other source of disadvantage on either roll.
    for branch, action, target in ((save, "attack", "prop:timber"),
                                   (clone_save(save, "-spell"), "cast", "fire-bolt prop:timber")):
        miss = act(branch, "miss", action, target, 19, 1)
        assert [die["sides"] for die in miss["rolls"]] == [20, 20]
        assert miss["details"]["events"][0]["type"] == "object-attack-missed"
        event, = miss["details"]["condition_events"]
        assert (event["type"], event["condition"], event["source"], event["target"]) == (
            "condition-consumed", "mocked", "mage", "worker")


def damage_timber(save, folder):
    prepare_timber_attack(save, folder)
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE scene_prop_damage; PRAGMA user_version=44;")
    assert props(save)["timber"]["hp"] == 18
    run("npc-add", save, "watch", "Watch Officer", "South Road", "guard")
    run("npc-goal", save, "watch", "hold")
    act(save, "fight", "fight", "watch", 19, 1)
    assert "within 5 feet" in play(save, "far", "attack", "prop:timber", fail=True)
    act(save, "approach-timber", "step", "8,4")
    missed, = act(save, "miss", "attack", "prop:timber", 1)["details"]["events"]
    assert missed["type"] == "object-attack-missed" and props(save)["timber"]["hp"] == 18
    act(save, "watch-holds", "enemy-turn", "")
    hit, = act(save, "strike", "attack", "prop:timber", 19, 6)["details"]["events"]
    assert hit["type"] == "object-damaged" and hit["damage_type"] == "bludgeoning" and hit["hp"] == 10
    assert scene(save)["terrain"][3][8] == "o"
    act(save, "watch-holds-again", "enemy-turn", "")
    assert "blocks that way" in play(save, "blocked-gate", "withdraw", "Treedale South Gate", fail=True)
    assert "cannot target a scene object" in play(save, "wrong-spell", "cast", "ray-of-frost prop:timber", fail=True)
    assert "Missing a manual d10" in play(save, "fire", "cast", "fire-bolt prop:timber",
                                         "--dice", "19", "5", fail=True)
    assert props(save)["timber"]["hp"] == 10
    repeat_save = clone_save(save, "-break-repeat")
    result = act(save, "fire", "cast", "fire-bolt prop:timber", 19, 5, 7)
    repeated = act(repeat_save, "fire", "cast", "fire-bolt prop:timber", 19, 5, 7)
    compare_scene_command(save, repeat_save, result, repeated)
    hit, broken = result["details"]["events"]
    assert result["details"]["scene_events"] == result["details"]["events"]
    assert result["details"]["event_ownership"] == [
        {"parent": {"collection": "spell_attack_result", "index": 0},
         "child": {"collection": "rule_events", "index": 0}},
        {"parent": {"collection": "spell_attack_result", "index": 0},
         "child": {"collection": "scene_events", "index": 0}},
        {"parent": {"collection": "scene_events", "index": 0},
         "child": {"collection": "scene_events", "index": 1}},
        {"parent": {"collection": "spell_attack_result", "index": 0},
         "child": {"collection": "rule_events", "index": 1}},
    ]
    attack, applied = result["details"]["rule_events"]
    assert attack["type"] == "attack" and attack["target"] == {"kind": "prop", "id": "timber"}
    assert attack["target_ref"]["kind"] == "prop" and attack["target_ref"]["id"] == "timber"
    assert hit["target_ref"] == attack["target_ref"]
    assert hit["candidates"] == [
        {"target": attack["target_ref"], "decision": "selected", "result_index": 0},
    ]
    assert applied["type"] == "damage" and applied["amount"] == hit["damage"]
    assert hit["damage_type"] == "fire" and hit["damage"] == 12
    assert broken["type"] == "object-broken" and broken["object"] == "timber"
    assert result["details"]["spell_slot_deltas"] == [0] * 9
    assert act(save, "fire", "cast", "fire-bolt prop:timber", 19, 5, 7)["replayed"]
    assert props(save)["timber"]["broken"] and scene(save)["terrain"][3][8] == "."
    act(save, "watch-waits", "enemy-turn", "")
    assert "already broken" in play(save, "again", "attack", "prop:timber", fail=True)
    act(save, "cross-open-link", "step", "11,4")
    assert scene(save)["area"] == "side-channel"
    act(save, "return-to-gate", "step", "8,4")
    assert "withdraw to Treedale South Gate" in play(save, "leave", "withdraw", "Treedale South Gate")
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def prop_fire_lights_the_board(save, folder):
    start_caster(save, 5)
    prepared = json.loads(MILL.read_text())
    prepared["layout"]["entrances"][0]["x"] = 7
    for obj in prepared["objects"]:
        if obj["id"] == "lamp":
            obj["lit"] = False
        elif obj["id"] == "sluice":
            obj["water_target"] = "timber"
    path = folder / "fire-and-water.json"
    path.write_text(json.dumps(prepared))
    run("scene-prepare", save, path)
    play(save, "road", "move", "South Road")
    act(save, "shift", "shift-prop", "timber 9,5", 18)
    run("npc-add", save, "watch", "Watch Officer", "South Road", "guard")
    run("npc-goal", save, "watch", "hold")
    act(save, "fight", "fight", "watch", 19, 1)
    assert not scene(save)["lit"] and "gauge" not in props(save)
    assert not actor_view(save, "watch")["visible_to_player"]
    assert "(watch) at" not in run("look", save)
    repeat_save = clone_save(save, "-ignite-repeat")
    light = act(save, "ignite", "cast", "fire-bolt prop:timber", 19, 18, 2, 2)
    repeated_light = act(repeat_save, "ignite", "cast", "fire-bolt prop:timber", 19, 18, 2, 2)
    compare_scene_command(save, repeat_save, light, repeated_light)
    assert [e["type"] for e in light["details"]["events"]] == ["object-damaged", "object-ignited"]
    assert light["details"]["scene_events"] == light["details"]["events"]
    assert light["details"]["event_ownership"] == [
        {"parent": {"collection": "spell_attack_result", "index": 0},
         "child": {"collection": "rule_events", "index": 0}},
        {"parent": {"collection": "spell_attack_result", "index": 0},
         "child": {"collection": "scene_events", "index": 0}},
        {"parent": {"collection": "scene_events", "index": 0},
         "child": {"collection": "scene_events", "index": 1}},
        {"parent": {"collection": "spell_attack_result", "index": 0},
         "child": {"collection": "rule_events", "index": 1}},
    ]
    assert props(save)["timber"]["burning"] and scene(save)["lit"] and "gauge" in props(save)
    assert actor_view(save, "watch")["visible_to_player"]
    assert "(watch) at" in run("look", save)
    act(save, "guard-holds", "enemy-turn", "")
    assert props(save)["timber"]["burning"] and actor_view(save, "watch")["visible_to_player"]
    assert props(save)["timber"]["hp"] == 12

    assert "within 5 feet" in play(save, "too-far", "open-water", "sluice", fail=True)
    act(save, "reach-timber", "step", "9,4")
    doused = act(save, "douse-timber", "douse-prop", "timber")
    assert [e["type"] for e in doused["details"]["events"]] == ["light-extinguished"]
    assert not props(save)["timber"]["burning"] and not props(save)["timber"]["wet"]
    assert not actor_view(save, "watch")["visible_to_player"]
    act(save, "guard-holds-again", "enemy-turn", "")
    relit = act(save, "relight", "cast", "fire-bolt prop:timber", 19, 18, 2, 2)
    assert relit["details"]["events"][-1]["type"] == "object-ignited"
    act(save, "guard-before-water", "enemy-turn", "")
    act(save, "to-sluice", "step", "10,4")
    water = act(save, "sluice", "open-water", "sluice")
    assert [e["type"] for e in water["details"]["events"]] == ["water-opened", "object-wet", "light-extinguished"]
    assert props(save)["timber"]["wet"] and not props(save)["timber"]["burning"]
    assert not scene(save)["lit"] and "gauge" not in props(save)
    assert not actor_view(save, "watch")["visible_to_player"]
    assert act(save, "sluice", "open-water", "sluice")["replayed"]
    act(save, "guard-waits", "enemy-turn", "")
    again = act(save, "wet-hit", "cast", "fire-bolt prop:timber", 19, 18, 2, 2)
    assert [e["type"] for e in again["details"]["events"]] == ["object-damaged"]
    assert not scene(save)["lit"]


def fire_spreads_on_the_world_clock(save, folder):
    start_caster(save, 5)
    prepared = json.loads(MILL.read_text())
    for obj in prepared["objects"]:
        if obj["id"] == "sluice":
            obj["water_target"] = "wet-card"
    for placement in prepared["layout"]["placements"]:
        if placement["object"] == "sluice":
            placement.update(area="covered-walk", x=7, y=6)
    for prop, material, area, x, y in (
        ("crate", "wood", "covered-walk", 9, 5),
        ("rags", "cloth", "covered-walk", 10, 5),
        ("wet-card", "paper", "covered-walk", 10, 4),
        ("stool", "wood", "side-channel", 11, 5),
    ):
        prepared["objects"].append({"id": prop, "name": prop, "description": "A prepared prop.",
                                    "material": material, "weight_lb": 5})
        prepared["layout"]["placements"].append({"object": prop, "area": area, "x": x, "y": y})
    path = folder / "spread.json"
    path.write_text(json.dumps(prepared))
    run("scene-prepare", save, path)
    play(save, "road", "move", "South Road")
    act(save, "wet-card", "open-water", "sluice")
    run("npc-add", save, "watch", "Watch Officer", "South Road", "guard")
    run("npc-goal", save, "watch", "hold")
    act(save, "fight", "fight", "watch", 19, 1)
    light = act(save, "ignite", "cast", "fire-bolt prop:timber", 19, 2, 2)
    assert "prop_fire" not in light["details"]
    assert all(not props(save)[name]["burning"] for name in ("crate", "rags", "wet-card"))

    # A version-45 save stored the lit flag but no fire schedule.
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE scene_prop_fire; PRAGMA user_version=45;")
    assert props(save)["timber"]["burning"] and props(save)["timber"]["hp"] == 14

    first = act(save, "first-interval", "enemy-turn", "")
    assert first["details"]["prop_fire"] == [
        {"object": "timber", "ticks": 1, "damage": 2, "hp": 12, "ignited": False, "broken": False},
        {"object": "crate", "ticks": 0, "damage": 0, "hp": 18, "ignited": True, "broken": False, "ignited_by": "timber"},
    ]
    assert act(save, "first-interval", "enemy-turn", "")["replayed"]
    assert props(save)["timber"]["hp"] == 12 and not props(save)["rags"]["burning"]
    act(save, "pass", "end-turn", "")
    second = act(save, "second-interval", "enemy-turn", "")
    reports = {item["object"]: item for item in second["details"]["prop_fire"]}
    assert reports["timber"]["hp"] == 10 and reports["crate"]["hp"] == 16
    assert reports["rags"]["ignited_by"] == "crate" and reports["rags"]["ticks"] == 0
    assert not props(save)["wet-card"]["burning"] and not props(save)["stool"]["burning"]

    # A longer wait in the burning scene coalesces damage by prop in one receipt.
    local = folder / "local-fire-wait.sqlite"
    with sqlite3.connect(save) as source, sqlite3.connect(local) as copy:
        source.backup(copy)
    act(local, "clear-exit", "step", "2,3")
    act(local, "pass-for-guard", "end-turn", "")
    play(local, "guard-leaves", "enemy-escape", "Willowbank")
    before = {name: props(local)[name]["hp"] for name in ("timber", "crate", "rags")}
    caught_up = act(local, "local-wait", "wait", "1")
    assert len(caught_up["details"]["prop_fire"]) == len(before)
    for event in caught_up["details"]["prop_fire"]:
        hp = before[event["object"]]
        assert event["ticks"] == (hp + 1) // 2 and event["damage"] == hp and event["broken"]
    assert act(local, "local-wait", "wait", "1")["replayed"]

    play(save, "leave", "withdraw", "Willowbank")
    waited = act(save, "wait", "wait", "1")
    assert "prop_fire" not in waited["details"]
    play(save, "return", "move", "South Road")
    assert all(props(save)[name]["broken"] and not props(save)[name]["burning"]
               for name in ("timber", "crate", "rags"))
    assert props(save)["wet-card"]["hp"] == 18 and props(save)["stool"]["hp"] == 18
    assert scene(save)["terrain"][3][8] == "."
    assert scene(save)["lit"]  # The authored lamp has no burn schedule.
    act(save, "cross", "approach", "side-channel")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM scene_prop_fire").fetchone() == (0,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def migrated_legacy(save, folder):
    start(save)
    path = draft(folder, "legacy", "South Road", [
        {"id": "crate", "name": "Crate", "description": "An empty wooden crate.", "weight_lb": 20},
    ])
    run("scene-prepare", save, path)
    play(save, "road", "move", "South Road")
    play(save, "shift", "shift-prop", "crate")
    with sqlite3.connect(save) as db:
        remove_scene_map_schema(db)
        db.execute("PRAGMA user_version=19")
    assert props(save)["crate"]["moved"] and props(save)["crate"]["reachable"]
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
    assert "already prepared or has been visited" in run("scene-prepare", save, MILL, fail=True)


def model():
    request = json.load(sys.stdin)
    if request["phase"] == "propose":
        assert request["state"]["scene"]["lit"]
        print(json.dumps({"action": "open-water", "target": "sluice"}))
    else:
        extinguished = request["resolution"]["details"]["events"][-1]
        assert extinguished["type"] == "light-extinguished" and extinguished["object"] == "lamp"
        assert not request["state"]["scene"]["lit"]
        print("The lamp sputters out and the gauge disappears into the dark.")


def free_text(save):
    start(save)
    run("scene-prepare", save, MILL)
    play(save, "road", "move", "South Road")
    act(save, "shift", "shift-prop", "timber", 18)
    act(save, "cross", "approach", "side-channel")
    adapter = Path(__file__).resolve().parents[1] / "narrator.py"
    command = [sys.executable, adapter, "--engine", str(Path(sys.argv[1]).resolve()),
               "--model", sys.executable, f"--model-arg={__file__}", "--model-arg=--stub",
               save, "worker", "free-text", "Could we put the lamp out without having to touch it? Open the gate."]
    result = subprocess.run(command, capture_output=True, text=True, timeout=15, check=True)
    assert "gauge disappears" in result.stdout
    assert not scene(save)["lit"]


if __name__ == "__main__":
    if sys.argv[1] == "--stub":
        model()
    else:
        with tempfile.TemporaryDirectory(prefix="treedale-props-") as directory:
            root = Path(directory)
            millrace(root / "millrace.sqlite", root)
            second_location(root / "second.sqlite", root)
            validation(root / "validation.sqlite", root)
            tactical(root / "tactics.sqlite")
            tactical_passage(root / "passage.sqlite", root)
            migrated_shifted_timber(root / "shifted.sqlite")
            damage_timber(root / "damage.sqlite", root)
            mocked_prop_attacks(root / "mocked.sqlite", root)
            prop_fire_lights_the_board(root / "fire-props.sqlite", root)
            fire_spreads_on_the_world_clock(root / "spread.sqlite", root)
            migrated_legacy(root / "legacy.sqlite", root)
            free_text(root / "narrator.sqlite")
        print("Versioned maps, placement and travel, tactical terrain, legacy saves, prop interactions, and narration passed.")
