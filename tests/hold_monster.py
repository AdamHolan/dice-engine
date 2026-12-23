"""Verify that Hold Monster uses the normal target, save, and paralysis paths."""

from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import affected, turn
from healing import spell_result
from scorching_ray import setup_targets
from smoke import PACK, run
from spell_slots import look, start_caster
from willowbank import play


def multiple_targets(save):
    start_caster(save, 11)
    assert look(save)["prepared_spells"].split(", ").count("hold-monster") == 1
    setup_targets(save, ["oak", "pine"])
    slots = look(save)["spell_slots"]
    assert "up to 1" in play(save, "count", "cast", "hold-monster oak,pine", fail=True)
    assert "distinct" in play(save, "duplicate", "cast", "hold-monster@6 oak,oak", fail=True)
    before_malformed = look(save)
    with sqlite3.connect(save) as db:
        journal_before_malformed = db.execute("SELECT count(*) FROM game_event").fetchone()
    for command_id, declaration in (("empty-middle", "hold-monster@6 oak,,pine"),
                                    ("empty-tail", "hold-monster@6 oak,pine,"),
                                    ("empty-head", "hold-monster@6 ,oak,pine")):
        assert play(save, command_id, "cast", declaration, fail=True)
        assert look(save) == before_malformed
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT count(*) FROM game_event").fetchone() == journal_before_malformed
    position(save, "pine", 15, 4)
    assert "within 30 feet" in play(save, "far-apart", "cast", "hold-monster@6 oak,pine", fail=True)
    position(save, "pine", 14, 4)
    request = "hold-monster@6 oak,pine"
    assert "Missing a manual d20" in play(save, "short", "cast", request, "--dice", "1", fail=True)
    assert look(save)["spell_slots"] == slots
    assert not affected(save, "oak") and not affected(save, "pine")

    result = spell_result(save, "both", "cast", request, 1, 2)
    assert [(event["rule"], event["type"], event["target"]["id"])
            for event in result["details"]["rule_events"]] == [
        ("hold-monster", "saving-throw", "oak"), ("hold-monster", "save-condition-resolved", "oak"),
        ("hold-monster", "saving-throw", "pine"), ("hold-monster", "save-condition-resolved", "pine"),
    ]
    assert [(event["type"], event["target"]) for event in result["details"]["condition_events"]] == [
        ("condition-applied", "oak"), ("condition-applied", "pine"),
    ]
    assert result["details"]["event_ownership"] == [
        {"parent": {"collection": "rule_events", "index": 0},
         "child": {"collection": "condition_events", "index": 0}},
        {"parent": {"collection": "rule_events", "index": 2},
         "child": {"collection": "condition_events", "index": 1}},
    ]
    repeat_save = save.with_name(save.stem + "-ownership-repeat.sqlite")
    start_caster(repeat_save, 11)
    setup_targets(repeat_save, ["oak", "pine"])
    position(repeat_save, "pine", 14, 4)
    repeated = spell_result(repeat_save, "both", "cast", request, 1, 2)
    assert repeated["rolls"] == result["rolls"] and repeated["details"] == result["details"]
    def durable(save_path):
        with sqlite3.connect(save_path) as db:
            return (
                db.execute("SELECT hp,slots_one,slots_two,slots_three FROM play_state WHERE id=1").fetchone(),
                db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
                db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                db.execute("SELECT * FROM encounter_condition ORDER BY source,target,kind").fetchall(),
                db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
            )
    assert durable(save) == durable(repeat_save)
    assert result["details"]["spell_slot_deltas"][5] == -1
    assert look(save)["concentration"] == "Hold Monster"
    replay = spell_result(save, "both", "cast", request, 1, 2)
    assert replay["replayed"] and replay["details"] == result["details"]

    release_result = spell_result(save, "oak-save", "enemy-turn", "", 20)
    release = release_result["details"]["condition_events"]
    assert [event["type"] for event in release] == ["condition-save-succeeded", "condition-saved"]
    assert [(event["rule"], event["type"]) for event in release_result["details"]["rule_events"]] == [
        ("hold-monster", "repeat-save-resolved"), ("hold-monster", "condition-cleaned-up"),
    ]
    stuck_result = spell_result(save, "pine-save", "enemy-turn", "", 1)
    stuck = stuck_result["details"]["condition_events"]
    assert [event["type"] for event in stuck] == ["condition-save-failed"]
    assert [(event["rule"], event["type"]) for event in stuck_result["details"]["rule_events"]] == [
        ("hold-monster", "repeat-save-resolved"),
    ]
    assert not affected(save, "oak") and affected(save, "pine")
    assert look(save)["concentration"] == "Hold Monster"
    dismissed = spell_result(save, "dismiss", "end-concentration", "")
    assert [(event["rule"], event["type"]) for event in dismissed["details"]["rule_events"]] == [
        ("hold-monster", "condition-cleaned-up"),
    ]
    assert not affected(save, "pine") and look(save)["concentration"] is None


def beast_form(save):
    start_caster(save, 9)
    run("npc-add", save, "mage", "Mage", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    spell_result(save, "wolf", "enemy-cast", "polymorph self wolf")
    assert "humanoid" in play(save, "person", "cast", "hold-person mage", fail=True)
    result = spell_result(save, "monster", "cast", "hold-monster mage", 1)
    event, = result["details"]["condition_events"]
    assert event["type"] == "condition-applied" and event["total"] == 2
    revert, = result["details"]["form_events"]
    assert revert["type"] == "form-concentration-ended"
    assert result["details"]["event_ownership"] == [
        {"parent": {"collection": "rule_events", "index": 0},
         "child": {"collection": "condition_events", "index": 0}},
        {"parent": {"collection": "rule_events", "index": 0},
         "child": {"collection": "form_events", "index": 0}},
    ]
    assert affected(save, "mage")
    turn(save, "released", "enemy-turn", "", 20)
    assert not affected(save, "mage")


def npc_hold_and_cure(save):
    start_caster(save, 9)
    run("npc-add", save, "mage", "Mage", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "healer", "Healer", "Willowbank", "archmage", "99", "0", "0")
    run("npc-side", save, "healer", "party")
    spell_result(save, "fight", "fight", "mage,healer", 1, 19, 10)
    position(save, "healer", 3, 5)
    held = spell_result(save, "held", "enemy-cast", "hold-monster player:worker", 1)
    assert held["details"]["condition_events"][0]["source"] == "mage"
    assert affected(save, "worker")
    cure = spell_result(save, "cure", "npc-cast", "lesser-restoration player")
    assert cure["details"]["condition_events"][0]["type"] == "condition-restored"
    assert not affected(save, "worker")


if __name__ == "__main__":
    assert "concentration-linked paralysis" in run("spell", PACK, "hold-monster")
    with tempfile.TemporaryDirectory(prefix="treedale-hold-monster-") as directory:
        root = Path(directory)
        multiple_targets(root / "cluster.sqlite")
        beast_form(root / "beast.sqlite")
        npc_hold_and_cure(root / "cure.sqlite")
    print("Hold Monster target limits, saves, concentration, beast forms, and restoration passed.")
