"""Targeted effects and their machine-readable outcomes across real saves."""

import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from actor_effects import caster, limits
from smoke import run
from terrain import place
from willowbank import play, remove_targeted_effects_schema


def cast(save, turn, variant, target, *dice, fail=False):
    manual = ("--dice", *map(str, dice)) if dice else ()
    output = run("cast-json", save, turn, "worker", "enlarge-reduce", variant, target, *manual, fail=fail)
    return output if fail else json.loads(output)


def snapshot(save):
    return json.loads(run("look-json", save))


def fight(save):
    caster(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "3")


def resisted_and_reduced(save):
    fight(save)
    before = snapshot(save)
    assert "active target" in cast(save, "absent", "reduce", "npc:absent", fail=True)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=10 WHERE npc_id='watch'")
    assert "visible within 30 feet" in cast(save, "range", "reduce", "npc:watch", fail=True)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=6 WHERE npc_id='watch'")
    place(save, 5, 4, "wall")
    assert "visible within 30 feet" in cast(save, "behind-wall", "reduce", "npc:watch", fail=True)
    place(save, 5, 4, "clear")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=4 WHERE npc_id='watch'")
    assert "used 1 of the 2" in cast(save, "bad-dice", "reduce", "npc:watch", 2, 3, fail=True)
    assert snapshot(save) == before
    saved = cast(save, "saved", "reduce", "npc:watch", 20)
    assert saved["rolls"] == [{"sides": 20, "face": 20}]
    assert saved["details"]["cast"] == {
        "status": "saved", "effect": "Reduce", "target": {"kind": "npc", "id": "watch"},
        "save": {"ability": "con", "dc": 14, "total": 21},
    }
    assert saved["details"]["events"] == [] and saved["details"]["second_level_slot_delta"] == -1
    assert snapshot(save)["concentration"] is None
    play(save, "miss", "enemy-melee", "--dice", "1")

    applied = cast(save, "reduce", "reduce", "npc:watch", 2)
    event, = applied["details"]["events"]
    assert event["type"] == "effect-applied" and event["source"] == "worker"
    assert event["target"] == {"kind": "npc", "id": "watch"} and event["effect"] == "Reduce"
    assert snapshot(save)["size_effect"] is None and limits(save)[0] == 150
    assert snapshot(save)["actors"][1]["size_effect"] == "Reduce"
    replay = cast(save, "reduce", "reduce", "npc:watch", 2)
    assert replay["replayed"] and replay["details"] == applied["details"]
    assert json.loads(run("journal-json", save, "reduce"))["details"] == applied["details"]
    assert "hits for 1 damage" in play(save, "short-hit", "enemy-melee", "--dice", "18", "2", "4", "17")
    assert snapshot(save)["actors"][1]["size_effect"] == "Reduce"

    play(save, "player-pass", "end-turn")
    lost = json.loads(run("play-json", save, "break", "worker", "enemy-melee", "--dice", "18", "2", "4", "2"))
    assert "Concentration breaks" in lost["message"]
    removed, = lost["details"]["events"]
    assert removed == {**event, "type": "effect-removed"}
    assert snapshot(save)["actors"][1]["size_effect"] is None
    assert snapshot(save)["concentration"] is None


def expiry(save):
    fight(save)
    applied = cast(save, "enlarge", "enlarge", "npc:watch", 2)
    assert applied["details"]["events"][0]["effect"] == "Enlarge"
    floor = play(save, "large-hit", "enemy-melee", "--dice", "18", "1", "3", "17")
    assert "hits for 5 damage" in floor, floor
    for i in range(9):
        play(save, f"pass-{i}", "end-turn")
        last = json.loads(run("play-json", save, f"miss-{i}", "worker", "enemy-melee", "--dice", "1"))
    assert last["details"]["events"][0]["type"] == "effect-removed"
    assert snapshot(save)["actors"][1]["size_effect"] is None


def willing_outside_combat(save):
    caster(save)
    run("npc-add", save, "helper", "Helper", "South Road", "guard")
    run("npc-size-consent", save, "helper", "yes")
    assert "not here" in cast(save, "remote", "enlarge", "npc:helper", fail=True)
    play(save, "road", "move", "South Road")
    run("npc-size-consent", save, "helper", "no")
    before = snapshot(save)
    with sqlite3.connect(save) as db:
        journal_before = db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall()
    assert "unwilling target needs an active encounter" in cast(
        save, "refused", "enlarge", "npc:helper", fail=True)
    assert snapshot(save) == before
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall() == journal_before
    run("npc-size-consent", save, "helper", "yes")
    result = cast(save, "helper-buff", "enlarge", "npc:helper")
    assert result["rolls"] == [] and result["details"]["cast"]["save"] is None
    assert snapshot(save)["effect_target"]["id"] == "helper"
    assert limits(save)[0] == 150
    swapped = cast(save, "self-buff", "enlarge", "self")
    removed, applied = swapped["details"]["events"]
    assert removed["type"] == "effect-removed" and removed["target"]["id"] == "helper"
    assert applied["target"]["id"] == "worker"
    assert limits(save)[0] == 300


def active_migration(save):
    caster(save)
    play(save, "self", "cast", "enlarge-reduce enlarge")
    with sqlite3.connect(save) as db:
        remove_targeted_effects_schema(db)
        db.execute("PRAGMA user_version=17")
    assert snapshot(save)["size_effect"] == "Enlarge" and limits(save)[0] == 300
    assert json.loads(run("journal-json", save, "self"))["details"] == {}
    play(save, "expiry", "wait", "1")
    assert snapshot(save)["size_effect"] is None and limits(save)[0] == 150


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-targeting-") as directory:
        root = Path(directory)
        resisted_and_reduced(root / "resist.sqlite")
        expiry(root / "expiry.sqlite")
        willing_outside_combat(root / "willing.sqlite")
        active_migration(root / "migration.sqlite")
    print("NPC and self targets, save outcomes, shared damage, concentration cleanup and JSON replay passed.")
