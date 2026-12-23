"""Structured target rejection receipts preserve legacy errors and roll back."""

import json
from pathlib import Path
import sqlite3
import subprocess
import tempfile

from encounters import create
from smoke import BIN, run
from spell_slots import start_caster
from terrain import place
from willowbank import play


def snapshot(save):
    with sqlite3.connect(save) as db:
        return (
            db.execute("SELECT hp,slots_one,slots_two,slots_three FROM play_state WHERE id=1").fetchone(),
            db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
            db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
            db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
            db.execute("SELECT x,y,kind FROM battlefield_terrain ORDER BY y,x").fetchall(),
            db.execute("SELECT location,prop,hp FROM scene_prop_damage ORDER BY location,prop").fetchall(),
            db.execute("SELECT location,prop,x,y FROM scene_prop_position ORDER BY location,prop").fetchall(),
            db.execute("SELECT location,id,moved,wet,water_open FROM scene_prop ORDER BY location,id").fetchall(),
        )


def rejected(save, command_id, action, target, expected_message, expected_ref, expected_reason):
    result = subprocess.run(
        [str(BIN), "play-json", str(save), command_id, "worker", action, target],
        capture_output=True, text=True, timeout=15,
    )
    assert result.returncode != 0 and expected_message in result.stderr, (result.stdout, result.stderr)
    receipt = json.loads(result.stdout)
    assert receipt["status"] == "rejected" and receipt["message"] == result.stderr.strip().removeprefix("dice: ")
    assert receipt["target_rejection"] == {
        "candidate": {"target": expected_ref, "decision": "rejected", "result_index": None},
        "reason": expected_reason,
    }, receipt
    return receipt


def spell_rejections(save):
    start_caster(save, 5)
    for name in ("oak", "pine"):
        run("npc-add", save, name, name, "Willowbank", "archmage", "99", "0", "0")
        run("npc-goal", save, name, "hold")
    run("npc-side", save, "oak", "party")
    play(save, "fight", "fight", "oak,pine", "--dice", "19", "1", "1")
    play(save, "reposition", "step", "1,4")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=8,y=4 WHERE npc_id='oak'")
        db.execute("UPDATE encounter_fighter SET x=14,y=4 WHERE npc_id='pine'")
    before = snapshot(save)
    rejected(save, "typed-range", "cast", "acid-splash pine", "within 60 feet",
             {"kind": "npc", "id": "pine"}, "out-of-range")
    assert snapshot(save) == before

    # Touch healing shares the same bounded range/line policy and emits a typed failure.
    rejected(save, "typed-healing-range", "cast", "cure-wounds pine", "reachable target within 5 feet",
             {"kind": "npc", "id": "pine"}, "out-of-range")
    assert snapshot(save) == before

    rejected(save, "typed-polymorph-range", "cast", "polymorph pine wolf", "visible target within 60 feet",
             {"kind": "npc", "id": "pine"}, "out-of-range")
    assert snapshot(save) == before

    before = snapshot(save)
    rejected(save, "typed-side", "cast", "acid-splash oak", "on your side",
             {"kind": "npc", "id": "oak"}, "same-side")
    assert snapshot(save) == before

    before = snapshot(save)
    rejected(save, "typed-missing-actor", "cast", "acid-splash specter", "not active",
             {"kind": "npc", "id": "specter"}, "not-found")
    assert snapshot(save) == before

    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET active=0 WHERE npc_id='pine'")
    before = snapshot(save)
    rejected(save, "typed-inactive-actor", "cast", "acid-splash pine", "not active",
             {"kind": "npc", "id": "pine"}, "not-active")
    assert snapshot(save) == before

    # An unavailable resource rejects a legal target before rolling or journaling.
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET active=1,x=2,y=4 WHERE npc_id='pine'")
        db.execute("UPDATE play_state SET slots_two=0 WHERE id=1")
    before = snapshot(save)
    error = play(save, "empty-slot", "cast", "inflict-wounds@2 pine", fail=True)
    assert "no second-level spell slots left" in error, error
    assert snapshot(save) == before

    # A blocked area aim is a typed scene-point rejection before slot spend or dice.
    with sqlite3.connect(save) as db:
        scene_id = db.execute("SELECT location_id FROM play_state WHERE id=1").fetchone()[0]
        db.execute("UPDATE play_state SET slots_two=1,slots_three=1 WHERE id=1")
    place(save, 3, 4, "wall")
    before = snapshot(save)
    rejected(save, "typed-blocked-moonbeam-point", "cast", "moonbeam 5,4", "open square in range",
             {"kind": "point", "scene": scene_id, "x": 5, "y": 4}, "no-line-of-effect")
    assert snapshot(save) == before

    place(save, 3, 4, "clear")
    place(save, 5, 4, "wall")
    before = snapshot(save)
    rejected(save, "typed-blocked-area-point", "cast", "fireball 5,4", "open square in range",
             {"kind": "point", "scene": scene_id, "x": 5, "y": 4}, "not-targetable")
    assert snapshot(save) == before


def weapon_rejection(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "engage", "fight", "watch", "--dice", "18", "2")
    # Leave melee reach without a random critical hit invalidating the target checks.
    play(save, "range-position", "step", "1,4", "--dice", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=15,y=8 WHERE npc_id='watch'")
    before = snapshot(save)
    rejected(save, "typed-shove-range", "shove", "watch", "reachable creature within 5 feet",
             {"kind": "npc", "id": "watch"}, "out-of-range")
    assert snapshot(save) == before
    for x in range(1, 16):
        place(save, x, 6, "wall")
    before = snapshot(save)
    rejected(save, "typed-weapon-line", "shoot", "watch", "wall blocks line of sight",
             {"kind": "npc", "id": "watch"}, "no-line-of-effect")
    assert snapshot(save) == before


def wrong_type_rejection(save):
    start_caster(save, 3)
    play(save, "granary", "move", "Willowbank Granary")
    play(save, "fight", "fight", "", "--dice", "18", "1")
    before = snapshot(save)
    rejected(save, "typed-humanoid", "cast", "hold-person granary-rat", "humanoid",
             {"kind": "npc", "id": "granary-rat"}, "wrong-type")
    assert snapshot(save) == before


def noncombat_actor_rejections(save):
    start_caster(save, 3)
    run("npc-add", save, "helper", "Helper", "South Road", "guard")
    for command, target, reason in (("missing-noncombat", "absent", "not-found"),
                                    ("remote-noncombat", "helper", "out-of-reach")):
        before = snapshot(save)
        rejected(save, command, "cast", f"enlarge-reduce enlarge {target}", "not here to receive",
                 {"kind": "npc", "id": target}, reason)
        assert snapshot(save) == before
    play(save, "road", "move", "South Road")
    run("npc-size-consent", save, "helper", "no")
    before = snapshot(save)
    rejected(save, "unwilling-noncombat", "cast", "enlarge-reduce enlarge helper",
             "An unwilling target needs an active encounter.",
             {"kind": "npc", "id": "helper"}, "unwilling")
    assert snapshot(save) == before
    run("npc-size-consent", save, "helper", "yes")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE npc_combatant SET hp=0 WHERE id='helper'")
    before = snapshot(save)
    rejected(save, "inactive-noncombat", "cast", "enlarge-reduce enlarge helper", "not here to receive",
             {"kind": "npc", "id": "helper"}, "not-active")
    assert snapshot(save) == before


def prop_rejections(save):
    start_caster(save, 5)
    fixture = Path(__file__).resolve().parents[1] / "fixtures" / "millrace.json"
    run("scene-prepare", save, fixture)
    play(save, "road", "move", "South Road")
    with sqlite3.connect(save) as db:
        scene_id = db.execute("SELECT location_id FROM play_state WHERE id=1").fetchone()[0]
    before = snapshot(save)
    rejected(save, "typed-scene-interaction-reach", "open-water", "sluice", "Approach side-channel",
             {"kind": "prop", "scene": scene_id, "id": "sluice"}, "out-of-reach")
    assert snapshot(save) == before
    run("npc-add", save, "watch", "Watch Officer", "South Road", "guard")
    run("npc-goal", save, "watch", "hold")
    play(save, "fight", "fight", "watch", "--dice", "19", "1")
    before = snapshot(save)
    rejected(save, "typed-missing-prop", "attack", "prop:absent", "There is no visible object",
             {"kind": "prop", "scene": scene_id, "id": "absent"}, "not-found")
    assert snapshot(save) == before
    rejected(save, "typed-far-prop", "attack", "prop:timber", "within 5 feet",
             {"kind": "prop", "scene": scene_id, "id": "timber"}, "out-of-range")
    assert snapshot(save) == before
    rejected(save, "typed-prop-kind", "cast", "ray-of-frost prop:timber", "cannot target a scene object",
             {"kind": "prop", "scene": scene_id, "id": "timber"}, "not-targetable")
    assert snapshot(save) == before


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-target-rejections-") as directory:
        root = Path(directory)
        spell_rejections(root / "spell.sqlite")
        weapon_rejection(root / "weapon.sqlite")
        wrong_type_rejection(root / "type.sqlite")
        prop_rejections(root / "prop.sqlite")
        noncombat_actor_rejections(root / "noncombat.sqlite")
    print("Typed target rejection receipts and rollback passed.")
