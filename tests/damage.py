"""Check group saves, defenses and recovery through the native game commands."""

import json
from pathlib import Path
import sqlite3
import tempfile
from unittest.mock import patch

from encounters import create
from smoke import BUNDLE, PACK, run
from terrain import place
from willowbank import play, remove_area_spell_schema, remove_simulation_schema


def fireball(save):
    create(save)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    run("npc-add", save, "north", "North Watch", "Willowbank", "guard")
    run("npc-add", save, "south", "South Watch", "Willowbank", "guard")
    run("npc-defense", save, "south", "fire", "resistance")
    place(save, 3, 6, "cover")
    play(save, "engage", "fight", "mage,north,south", "--dice", "8", "18", "2", "1")
    with sqlite3.connect(save) as db:
        before_invalid = (db.execute("SELECT hp,slots_three FROM npc_combatant WHERE id='mage'").fetchone(),
                          db.execute("SELECT count(*) FROM game_event").fetchone())
    assert "open square" in play(save, "bad-target", "enemy-cast", "fireball 3,6", fail=True)
    with sqlite3.connect(save) as db:
        after_invalid = (db.execute("SELECT hp,slots_three FROM npc_combatant WHERE id='mage'").fetchone(),
                         db.execute("SELECT count(*) FROM game_event").fetchone())
    assert after_invalid == before_invalid
    request = ("enemy-cast", "fireball 3,8", "--dice", "1", "1", "1", "1", "1", "1", "1", "2")
    with sqlite3.connect(save) as db:
        before = (db.execute("SELECT hp,slots_three FROM play_state WHERE id=1").fetchone(),
                  db.execute("SELECT count(*) FROM game_event").fetchone())
    assert "Missing a manual d20" in play(save, "incomplete", *request, "13", fail=True)
    with sqlite3.connect(save) as db:
        after = (db.execute("SELECT hp,slots_three FROM play_state WHERE id=1").fetchone(),
                 db.execute("SELECT count(*) FROM game_event").fetchone())
    assert after == before
    assert "Third-level slots 1" in run("npc", save, "mage")
    assert "HP 10/10" in run("look", save)
    outcome = play(save, "burst", *request, "13", "20", "2")
    assert "9 fire damage (DC 17)" in outcome
    assert "Reed saves (17, cover +2) and takes 4" in outcome, outcome
    assert "South Watch fails" in outcome and "takes 4 fire damage" in outcome
    assert "North Watch" not in outcome
    assert "HP 7/11" in run("npc", save, "south")
    assert "HP 11/11" in run("npc", save, "north")
    assert "Third-level slots 0" in run("npc", save, "mage")
    assert "HP 6/10" in run("look", save)
    assert "(replayed)" in play(save, "burst", *request, "13", "20", "2")
    with sqlite3.connect(save) as db:
        before = (db.execute("SELECT hp,slots_three FROM play_state WHERE id=1").fetchone(),
                  db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                  db.execute("SELECT count(*) FROM game_event").fetchone())
    changed = ("enemy-cast", "fireball 3,8", "--dice", "1", "1", "1", "1", "1", "1", "1", "3",
               "13", "20", "2")
    assert "already belongs to a different action" in play(save, "burst", *changed, fail=True)
    with sqlite3.connect(save) as db:
        after = (db.execute("SELECT hp,slots_three FROM play_state WHERE id=1").fetchone(),
                 db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                 db.execute("SELECT count(*) FROM game_event").fetchone())
    assert after == before


def old_save_and_recovery(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "engage", "fight", "watch", "--dice", "2", "18")
    with sqlite3.connect(save) as db:
        remove_simulation_schema(db)
        db.executescript("ALTER TABLE npc_combatant DROP COLUMN defenses;"
                         "ALTER TABLE play_state DROP COLUMN death_successes;"
                         "ALTER TABLE play_state DROP COLUMN slots_three;"
                         "ALTER TABLE play_state DROP COLUMN death_failures; PRAGMA user_version=5;")
    assert "You are down" in play(save, "drop", "enemy-melee", "--dice", "20", "6", "6")
    assert "unconscious" in play(save, "cannot-attack", "attack", fail=True)
    for i, die in enumerate(("1", "10", "11", "12")):
        result = play(save, f"save-{i}", "death-save", "--dice", die)
        if i < 3:
            assert "stops attacking" in play(save, f"wait-{i}", "enemy-turn")
    assert "You stabilize" in result
    assert "Unconscious and stable." in run("look", save)
    assert "regain 1 HP after 2 hours" in play(save, "heal", "recover", "--dice", "2")
    assert "(replayed)" in play(save, "heal", "recover", "--dice", "2")
    assert "Day 1, 19:40:" in run("look", save)
    assert "HP 1/10" in run("look", save)
    backup, = save.parent.glob(save.name + ".v5-backup.*")
    with sqlite3.connect(backup.as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (5,)


def player_spells(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    run("npc-defense", save, "watch", "force", "immunity")
    play(save, "engage", "fight", "mage,watch", "--dice", "18", "10", "1")
    bait = cast_result(save, "bait", "cast", "fireball 5,4")["area_cast"]
    assert bait["status"] == "countered" and not bait["targets"] and bait["damage_pool"] == 0
    assert bait["counterspell"] == {"caster": "mage", "slot_level": 3}
    assert "Third-level slots: 1" in run("look", save)
    play(save, "wait-mage", "enemy-melee", "--dice", "1")
    play(save, "wait-watch", "enemy-turn")
    cast = play(save, "upcast", "cast", "magic-missile@3 watch", "--dice", "4", "4", "4", "4", "4")
    assert "for 0 force damage" in cast and cast.count("d4:4") == 5
    assert "First-level slots: 4" in run("look", save)
    assert "Third-level slots:" not in run("look", save)
    assert "HP 11/11" in run("npc", save, "watch")


def cast_result(save, turn, action, request, *faces):
    dice = ("--dice", *map(str, faces)) if faces else ()
    result = run("play-json", save, turn, "worker", action, request, *dice)
    return json.loads(result)["details"]


def definition_only_variant(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "edge", "Edge Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "edge", "--dice", "19", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=7,y=4 WHERE npc_id='edge'")
    result = json.loads(run("play-json", save, "variant", "worker", "cast", "fireball 4,4", "--dice", "1", "1"))
    cast = result["details"]["area_cast"]
    assert [roll["sides"] for roll in result["rolls"]] == [6, 6]
    assert cast["damage_pool"] == 2 and cast["targets"] == []
    assert cast["aim_ref"]["x"] == 4 and cast["aim_ref"]["y"] == 4
    return result["details"]


def receipt_overflow(save):
    actor_id = "p" + "x" * 62
    npc_ids = [f"n{index}" + "x" * 61 for index in range(7)]
    run("init", save, BUNDLE)
    run("actor-add", save, actor_id, "Receipt Tester", "5", "14", "14", "18", "16", "12", "10", "perception")
    run("play", save, "arrive", actor_id, "start", "caster")
    for index, npc_id in enumerate(npc_ids):
        run("npc-add", save, npc_id, f"Guard {index}", "Willowbank", "guard")
    run("play", save, "engage", actor_id, "fight", ",".join(npc_ids), "--dice",
        *map(str, [18] + [1] * 7))
    with sqlite3.connect(save) as db:
        before = (db.execute("SELECT hp,slots_three FROM play_state WHERE id=1").fetchone(),
                  db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                  db.execute("SELECT count(*) FROM game_event").fetchone())
    error = run("play", save, "overflow", actor_id, "cast", "fireball 7,4", "--dice",
                *map(str, [1] * 16), fail=True)
    assert "rule receipt reached its event limit" in error.lower(), error
    with sqlite3.connect(save) as db:
        after = (db.execute("SELECT hp,slots_three FROM play_state WHERE id=1").fetchone(),
                 db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                 db.execute("SELECT count(*) FROM game_event").fetchone())
    assert after == before


def late_event_write_failure(save):
    create(save)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    run("npc-add", save, "north", "North Watch", "Willowbank", "guard")
    run("npc-add", save, "south", "South Watch", "Willowbank", "guard")
    play(save, "engage", "fight", "mage,north,south", "--dice", "8", "18", "2", "1")
    with sqlite3.connect(save) as db:
        db.execute("CREATE TRIGGER fail_late_receipt BEFORE INSERT ON game_event "
                   "WHEN NEW.id='late-error' BEGIN "
                   "SELECT RAISE(ABORT,'forced late receipt write failure'); END")

    def durable_snapshot():
        with sqlite3.connect(save) as db:
            return (
                db.execute("SELECT hp,slots_three,slots_two,slots_one FROM play_state WHERE id=1").fetchone(),
                db.execute("SELECT id,hp,slots_three FROM npc_combatant ORDER BY id").fetchall(),
                db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
                db.execute("SELECT seat,npc_id,x,y,active FROM encounter_fighter ORDER BY seat").fetchall(),
                db.execute("SELECT count(*) FROM game_event").fetchone(),
            )

    before = durable_snapshot()
    error = play(save, "late-error", "enemy-cast", "fireball 3,8", "--dice",
                 "1", "1", "1", "1", "1", "1", "1", "2", "13", "20", "2", fail=True)
    assert "late receipt write failure" in error.lower(), error
    assert durable_snapshot() == before


def typed_damage_source_receipts(folder):
    def setup(save, with_bow=False):
        run("init", save, BUNDLE)
        run("actor-add", save, "worker", "Reed", "9", "14", "14", "18", "16", "12", "10", "perception")
        play(save, "arrive", "start", "caster")
        if with_bow:
            with patch.dict("os.environ", {"TREEDALE_PACK": str(PACK)}):
                play(save, "shortbow", "grant-item", "Shortbow")
                play(save, "arrow", "grant-item", "+1 Arrows")
        run("npc-add", save, "mage", "Mage", "Willowbank", "archmage", "99", "0", "0")
        run("npc-defense", save, "mage", "piercing", "resistance")
        play(save, "fight", "fight", "mage", "--dice", "19", "1")
        with sqlite3.connect(save) as db:
            db.execute("UPDATE encounter_fighter SET x=9,y=4 WHERE npc_id='mage'")

    weapon_save = folder / "weapon.sqlite"
    setup(weapon_save, with_bow=True)
    weapon_result = json.loads(run("play-json", weapon_save, "weapon", "worker", "shoot",
                                   "mage|+1 Arrows", "--dice", "11", "4"))
    weapon = weapon_result["details"]["weapon_attack"]

    spell_save = folder / "spell.sqlite"
    setup(spell_save)
    spell_result = json.loads(run("play-json", spell_save, "insect-plague", "worker", "cast",
                                  "insect-plague 11,4", "--dice", "1", "1", "2", "3", "1"))
    events = spell_result["details"]["rule_events"]
    spell_damage, = [event for event in events if event["type"] == "damage"]
    hazard_damage, = [event for event in spell_result["details"]["hazard_events"] if event["type"] == "damage"]

    assert (weapon["damage_type"], weapon["raw_damage"], weapon["damage"]) == ("piercing", 7, 3)
    assert (spell_damage["damage_type"], spell_damage["rolled_damage"], spell_damage["amount"]) == ("piercing", 7, 3)
    assert (hazard_damage["damage_type"], hazard_damage["rolled_damage"], hazard_damage["damage"]) == (
        "piercing", 7, 3,
    )
    assert weapon["target"] == spell_damage["target"] == {"kind": "npc", "id": "mage"}
    assert hazard_damage["target"] == "mage"


def directional_cone(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    for npc in ("east", "northeast", "southeast"):
        run("npc-add", save, npc, npc.title(), "Willowbank", "guard")
    play(save, "fight", "fight", "east,northeast,southeast", "--dice", "18", "3", "2", "1")
    assert "different on-board square" in play(save, "invalid", "cast", "burning-hands@2 3,4", fail=True)
    assert "Missing a manual d20" in play(save, "incomplete", "cast", "burning-hands@2 7,1",
                                         "--dice", "1", "1", "2", "2", fail=True)
    result = cast_result(save, "fan", "cast", "burning-hands@2 7,1", 1, 1, 2, 2, 1)
    events = result["rule_events"]
    assert [event["type"] for event in events] == [
        "spell-slot-spent", "area-targets-selected", "saving-throw", "damage",
    ]
    assert events[1]["count"] == 1 and events[2]["target"]["id"] == "northeast"
    assert events[1]["targets"] == [{"kind": "npc", "id": "northeast"}]
    assert events[1]["candidates"] == [
        {"target": {"kind": "player", "id": "worker"}, "decision": "outside-footprint", "result_index": None},
        {"target": {"kind": "npc", "id": "east"}, "decision": "outside-footprint", "result_index": None},
        {"target": {"kind": "npc", "id": "northeast"}, "decision": "selected", "result_index": 0},
        {"target": {"kind": "npc", "id": "southeast"}, "decision": "outside-footprint", "result_index": None},
    ]
    assert isinstance(events[2]["total"], int) and events[2]["saved"] is False
    cast = result["area_cast"]
    assert result["second_level_slot_delta"] == -1 and result["first_level_slot_delta"] == 0
    assert cast["origin"] == [3, 4] and cast["aim"] == [7, 1]
    assert cast["origin_ref"] == {"kind": "point", "scene": "location/index/0", "x": 3, "y": 4}
    assert cast["aim_ref"] == {"kind": "point", "scene": "location/index/0", "x": 7, "y": 1}
    assert cast["slot_level"] == 2 and cast["damage_pool"] == 6 and cast["dc"] == 14
    assert [(hit["id"], hit["damage"]) for hit in cast["targets"]] == [("northeast", 6)]
    assert "HP 5/11" in run("npc", save, "northeast")
    assert "HP 11/11" in run("npc", save, "east")
    replay = json.loads(run("journal-json", save, "fan"))
    assert replay["details"] == result


def burning_hands_shared_pool(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "resistant", "Resistant Guard", "Willowbank", "guard")
    run("npc-add", save, "failed", "Failed Guard", "Willowbank", "guard")
    run("npc-defense", save, "resistant", "fire", "resistance")
    play(save, "fight", "fight", "resistant,failed", "--dice", "18", "3", "2")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=5,y=4 WHERE npc_id='resistant'")
        db.execute("UPDATE encounter_fighter SET x=6,y=4 WHERE npc_id='failed'")
    receipt = json.loads(run("play-json", save, "hands", "worker", "cast", "burning-hands 7,4",
                             "--dice", "1", "2", "3", "20", "1"))
    result = receipt["details"]
    cast = result["area_cast"]
    assert [roll["sides"] for roll in receipt["rolls"]] == [6, 6, 6, 20, 20]
    assert cast["damage_pool"] == 6
    assert [(hit["id"], hit["saved"], hit["damage"]) for hit in cast["targets"]] == [
        ("resistant", True, 1), ("failed", False, 6),
    ]
    selected = next(event for event in result["rule_events"] if event["type"] == "area-targets-selected")
    saves = [event["target"]["id"] for event in result["rule_events"] if event["type"] == "saving-throw"]
    assert selected["targets"] == [
        {"kind": "npc", "id": "resistant"}, {"kind": "npc", "id": "failed"},
    ]
    assert saves == ["resistant", "failed"]
    assert result["first_level_slot_delta"] == -1


def burning_hands_extreme_saves(save, face, saved):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    for npc in ("resistant", "failed"):
        run("npc-add", save, npc, npc.title(), "Willowbank", "guard")
    run("npc-defense", save, "resistant", "fire", "resistance")
    play(save, "fight", "fight", "resistant,failed", "--dice", "18", "3", "2")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=5,y=4 WHERE npc_id='resistant'")
        db.execute("UPDATE encounter_fighter SET x=6,y=4 WHERE npc_id='failed'")
    result = cast_result(save, "hands-extreme", "cast", "burning-hands 7,4", 1, 2, 3, face, face)
    cast = result["area_cast"]
    assert cast["damage_pool"] == 6
    assert [(hit["id"], hit["saved"], hit["damage"]) for hit in cast["targets"]] == [
        ("resistant", saved, 1 if saved else 3),
        ("failed", saved, 3 if saved else 6),
    ]
    saves = [event for event in result["rule_events"] if event["type"] == "saving-throw"]
    assert [(event["target"]["id"], event["saved"]) for event in saves] == [
        ("resistant", saved), ("failed", saved),
    ]


def empty_area(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "far", "Far Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "far", "--dice", "18", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=14,y=8 WHERE npc_id='far'")
    result = cast_result(save, "empty-cone", "cast", "burning-hands 7,1", 1, 1, 1)
    assert [event["type"] for event in result["rule_events"]] == [
        "spell-slot-spent", "area-targets-selected",
    ]
    assert result["rule_events"][1]["count"] == 0
    assert result["rule_events"][1]["candidates"] == [
        {"target": {"kind": "player", "id": "worker"}, "decision": "outside-footprint", "result_index": None},
        {"target": {"kind": "npc", "id": "far"}, "decision": "outside-footprint", "result_index": None},
    ]
    assert result["area_cast"]["targets"] == []
    replay = json.loads(run("journal-json", save, "empty-cone"))
    assert replay["details"] == result


def inactive_area_candidate(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "departed", "Departed Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "departed", "--dice", "18", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=5,y=4,active=0 WHERE npc_id='departed'")
    result = cast_result(save, "inactive-cone", "cast", "burning-hands 7,4", 1, 1, 1)
    selected = next(event for event in result["rule_events"] if event["type"] == "area-targets-selected")
    assert selected["targets"] == []
    assert selected["candidates"] == [
        {"target": {"kind": "player", "id": "worker"}, "decision": "outside-footprint", "result_index": None},
        {"target": {"kind": "npc", "id": "departed"}, "decision": "inactive", "result_index": None},
    ]
    assert result["area_cast"]["targets"] == []


def deterministic_area_repeat(first_save, second_save):
    def resolve(save):
        run("init", save, BUNDLE)
        run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
        play(save, "arrive", "start", "caster")
        run("npc-add", save, "east", "East Guard", "Willowbank", "guard")
        play(save, "fight", "fight", "east", "--dice", "18", "1")
        with sqlite3.connect(save) as db:
            db.execute("UPDATE encounter_fighter SET x=5,y=4 WHERE npc_id='east'")
        receipt = json.loads(run("play-json", save, "repeat-cast", "worker", "cast",
                                 "burning-hands 7,4", "--dice", "1", "2", "3", "20"))
        with sqlite3.connect(save) as db:
            durable = (
                db.execute("SELECT hp,slots_one FROM play_state WHERE id=1").fetchone(),
                db.execute("SELECT action_spent FROM encounter WHERE id=1").fetchone(),
                db.execute("SELECT f.npc_id,f.x,f.y,f.active,coalesce(n.hp,-1) "
                           "FROM encounter_fighter f LEFT JOIN npc_combatant n ON n.id=f.npc_id "
                           "ORDER BY f.seat").fetchall(),
            )
        return receipt["rolls"], receipt["details"], durable

    assert resolve(first_save) == resolve(second_save)


def empty_burst(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "far", "Far Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "far", "--dice", "18", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=14,y=8 WHERE npc_id='far'")
    receipt = json.loads(run("play-json", save, "empty-burst", "worker", "cast", "fireball 8,1",
                             "--dice", *(["1"] * 8)))
    result = receipt["details"]
    assert [event["type"] for event in result["rule_events"]] == [
        "spell-slot-spent", "area-targets-selected",
    ]
    assert result["rule_events"][1]["count"] == 0
    assert len(receipt["rolls"]) == 8 and all(roll["sides"] == 6 for roll in receipt["rolls"])
    assert result["area_cast"]["damage_pool"] == 8
    assert result["area_cast"]["targets"] == []
    replay = json.loads(run("journal-json", save, "empty-burst"))
    assert replay["details"] == result


def lightning_line(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")
    npcs = ("near", "north", "south", "middle", "left", "right", "behind")
    for npc in npcs:
        run("npc-add", save, npc, npc.title(), "Willowbank", "guard")
    run("npc-defense", save, "near", "fire", "immunity")
    with sqlite3.connect(save) as db:
        remove_area_spell_schema(db)
        db.execute("PRAGMA user_version=20")
    run("npc-defense", save, "near", "lightning", "resistance")
    run("npc-defense", save, "middle", "lightning", "immunity")
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT (defenses >> 6) & 3 FROM npc_combatant WHERE id='near'").fetchone() == (2,)
    place(save, 7, 4, "wall")
    play(save, "fight", "fight", ",".join(npcs), "--dice", "18", *("1",) * len(npcs))
    result = cast_result(save, "bolt", "cast", "lightning-bolt 4,4", 2, 1, 1, 1, 1, 1, 1, 1, 20, 1)
    cast = result["area_cast"]
    assert result["third_level_slot_delta"] == -1
    assert cast["damage_pool"] == 9 and cast["damage_type"] == "lightning"
    assert [(hit["id"], hit["damage"], hit["saved"]) for hit in cast["targets"]] == [
        ("near", 2, True), ("middle", 0, False),
    ]
    assert "HP 9/11" in run("npc", save, "near")
    assert "HP 11/11" in run("npc", save, "behind")


def enemy_cone(save):
    create(save)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    play(save, "ward", "cast", "shield-of-faith")
    play(save, "hand-off", "end-turn")
    receipt = cast_result(save, "cone", "enemy-cast", "burning-hands 3,4", 3, 3, 3, 20, 1)
    cast = receipt["area_cast"]
    assert cast["caster"] == "mage" and cast["slot_level"] == 1 and cast["dc"] == 17
    assert cast["targets"] == [
        {"id": "worker", "kind": "player", "save_total": 22, "saved": True, "cover": 0, "damage": 4},
    ]
    assert receipt["first_level_slot_delta"] == 0 and receipt["hp_delta"] == -4
    assert "First-level slots 0" in run("npc", save, "mage")
    assert not json.loads(run("look-json", save))["concentration"]


def main():
    assert "third-level casting" in run("spell", PACK, "fireball")
    with tempfile.TemporaryDirectory(prefix="treedale-damage-") as directory:
        folder = Path(directory)
        fireball(folder / "fireball.sqlite")
        old_save_and_recovery(folder / "recovery.sqlite")
        player_spells(folder / "player.sqlite")
        directional_cone(folder / "cone.sqlite")
        burning_hands_shared_pool(folder / "burning-hands.sqlite")
        burning_hands_extreme_saves(folder / "burning-hands-all-save.sqlite", 20, True)
        burning_hands_extreme_saves(folder / "burning-hands-no-saves.sqlite", 1, False)
        empty_area(folder / "empty-area.sqlite")
        inactive_area_candidate(folder / "inactive-area.sqlite")
        deterministic_area_repeat(folder / "repeat-a.sqlite", folder / "repeat-b.sqlite")
        empty_burst(folder / "empty-burst.sqlite")
        lightning_line(folder / "line.sqlite")
        enemy_cone(folder / "enemy-cone.sqlite")
        typed_damage_source_receipts(folder)
        receipt_overflow(folder / "receipt-overflow.sqlite")
        late_event_write_failure(folder / "late-event-write.sqlite")
    print("Area saves, typed damage, death saves, recovery and save migration passed.")


if __name__ == "__main__":
    main()
