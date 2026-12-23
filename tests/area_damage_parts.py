"""Check mixed and single damage pools through normal area spell commands."""

import json
from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def flame_strike(save):
    start_caster(save, 11)
    run("npc-add", save, "saved", "Resistant Guard", "Willowbank", "guard")
    run("npc-add", save, "failed", "Radiant-Immune Mage", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "outside", "Distant Guard", "Willowbank", "guard")
    run("npc-defense", save, "saved", "fire", "resistance")
    run("npc-defense", save, "failed", "fire", "vulnerability")
    run("npc-defense", save, "failed", "radiant", "immunity")
    spell_result(save, "engage", "fight", "saved,failed,outside", 19, 3, 2, 1)
    position(save, "saved", 9, 4)
    position(save, "failed", 10, 4)
    position(save, "outside", 12, 4)

    request = "flame-strike@6 9,4"
    pools = (1, 1, 1, 1, 3, 1, 2, 3, 3)
    opening_slots = look(save)["spell_slots"]
    incomplete = play(save, "incomplete", "cast", request,
                      "--dice", *map(str, pools), "20", fail=True)
    assert "Missing a manual d20" in incomplete, incomplete
    assert look(save)["spell_slots"] == opening_slots
    assert "HP 11/11" in run("npc", save, "saved")

    result = spell_result(save, "strike", "cast", request, *pools, 20, 1)
    details = result["details"]
    assert details["spell_slot_deltas"] == [0, 0, 0, 0, 0, -1, 0, 0, 0]
    assert [roll["sides"] for roll in result["rolls"]] == [6] * 9 + [20, 20]
    cast = details["area_cast"]
    assert cast["spell"] == "flame-strike" and cast["slot_level"] == 6 and cast["damage_pool"] == 7
    assert cast["pool_groups"] == [
        {"damage_type": "fire", "first_die": 0, "dice": 5, "sides": 6, "bonus": 0},
        {"damage_type": "radiant", "first_die": 5, "dice": 4, "sides": 6, "bonus": 0},
    ]
    assert cast["damage_parts"] == [
        {"damage_type": "fire", "pool": 7},
        {"damage_type": "radiant", "pool": 9},
    ]
    hits = {hit["id"]: hit for hit in cast["targets"]}
    assert set(hits) == {"saved", "failed"}
    assert hits["saved"]["saved"] and hits["saved"]["damage"] == 5, hits["saved"]
    assert hits["saved"]["damage_parts"] == [
        {"damage_type": "fire", "damage": 1},
        {"damage_type": "radiant", "damage": 4},
    ]
    assert not hits["failed"]["saved"] and hits["failed"]["damage"] == 14
    assert hits["failed"]["damage_parts"] == [
        {"damage_type": "fire", "damage": 14},
        {"damage_type": "radiant", "damage": 0},
    ]
    damage_events = [event for event in details["rule_events"] if event["type"] == "damage"]
    assert [(event["target"]["id"], event["amount"], event["damage_parts"]) for event in damage_events] == [
        ("saved", 5, [
            {"damage_type": "fire", "pool": 7, "damage": 1},
            {"damage_type": "radiant", "pool": 9, "damage": 4},
        ]),
        ("failed", 14, [
            {"damage_type": "fire", "pool": 7, "damage": 14},
            {"damage_type": "radiant", "pool": 9, "damage": 0},
        ]),
    ]
    assert "HP 6/11" in run("npc", save, "saved")
    assert "HP 85/99" in run("npc", save, "failed")
    assert "HP 11/11" in run("npc", save, "outside")
    replay = json.loads(run("journal-json", save, "strike"))
    assert replay["details"] == details
    assert "HP 85/99" in run("npc", save, "failed")


def flame_strike_checks_concentration_once(save):
    start_caster(save, 11)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=60,max_hp=60 WHERE id=1")
    run("npc-add", save, "mage", "Mage", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "engage", "fight", "mage", 19, 1)
    position(save, "mage", 9, 4)
    spell_result(save, "ward", "cast", "shield-of-faith")
    spell_result(save, "pass", "end-turn", "")

    result = spell_result(save, "enemy-strike", "enemy-cast", "flame-strike 3,4", *([5] * 8), 1, 15)
    details = result["details"]
    assert [roll["sides"] for roll in result["rolls"]] == [6] * 8 + [20, 20]
    hit, = details["area_cast"]["targets"]
    assert hit["id"] == "worker" and not hit["saved"]
    assert hit["damage"] == 40 and details["hp_delta"] == -40
    # Constitution +4 makes 19, which only fails against the combined damage's DC 20.
    assert not look(save)["concentration"]


def circle_of_death(save):
    start_caster(save, 13)
    run("npc-add", save, "guard", "Guard", "Willowbank", "guard")
    run("npc-add", save, "immune", "Necrotic-Immune Guard", "Willowbank", "guard")
    run("npc-defense", save, "immune", "necrotic", "immunity")
    spell_result(save, "engage", "fight", "guard,immune", 19, 2, 1)
    position(save, "guard", 14, 4)
    position(save, "immune", 15, 4)

    result = spell_result(save, "circle", "cast", "circle-of-death@7 15,4",
                          *([1] * 9), 2, 20, 20, 1)
    details = result["details"]
    assert details["spell_slot_deltas"] == [0, 0, 0, 0, 0, 0, -1, 0, 0]
    assert [roll["sides"] for roll in result["rolls"]] == [6] * 10 + [20, 20, 20]
    cast = details["area_cast"]
    assert cast["spell"] == "circle-of-death" and cast["slot_level"] == 7
    assert cast["damage_type"] == "necrotic" and cast["damage_pool"] == 11
    assert {hit["id"]: (hit["saved"], hit["damage"]) for hit in cast["targets"]} == {
        "worker": (True, 5), "guard": (True, 5), "immune": (False, 0),
    }
    assert details["hp_delta"] == -5
    assert "HP 6/11" in run("npc", save, "guard")
    assert "HP 11/11" in run("npc", save, "immune")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-area-damage-") as directory:
        root = Path(directory)
        flame_strike(root / "flame-strike.sqlite")
        flame_strike_checks_concentration_once(root / "concentration.sqlite")
        circle_of_death(root / "circle-of-death.sqlite")
    print("Flame Strike and Circle of Death passed upcasts, independent saves, and typed defenses.")
