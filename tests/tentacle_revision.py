"""Compare Black Tentacles casts and later turns across compiled rule revisions."""

import os
import sqlite3
from unittest.mock import patch

import smoke
from effect_identity import durable
from hazards import add_mage
from healing import spell_result
from spell_slots import start_caster
from willowbank import play


def edit_tentacles(document):
    rule = next(rule for rule in document["definitions"] if rule["id"] == "black-tentacles")
    rule.update(pool_scope="per-event", save_success={"numerator": 1, "denominator": 2},
                pool={"base_level": 4, "count": 1, "sides": 8, "per_slot": 1, "bonus": 2},
                second_pool={"count": 1, "sides": 4, "per_slot": 1, "bonus": 1},
                second_damage_type="fire")
    # Half damage needs the pool on both outcomes.
    next(step for step in rule["steps"] if step["op"] == "roll-pool").pop("when")


def active_area(save, hp, held):
    with sqlite3.connect(save) as db:
        db.row_factory = sqlite3.Row
        assert db.execute("SELECT hp FROM npc_combatant WHERE id='mage'").fetchone()[0] == hp
        area, = db.execute("SELECT * FROM encounter_cloud")
        assert (area["source"], area["level"], area["held"], area["rule_snapshot_version"]) == (
            0, 5, 2 if held else 0, 3)
        return dict(area)


def check_custom_hit(result, saved, casting):
    # The fire-resistant mage gets a save on cast, and only while free thereafter.
    rolls_save = casting or saved
    first = int(rolls_save)
    assert [r["sides"] for r in result["rolls"]] == [20] * first + [8, 8, 4, 4]
    events = result["details"]["rule_events"]
    assert [e["type"] for e in events] == (
        ["area-targets-selected"] + ["saving-throw"] * first
        + ["damage-pool-rolled", "damage", "restraint-resolved"])
    pool, damage, restraint = events[-3:]
    assert pool["scope"] == "per-event" and pool["pool_groups"] == [
        {"damage_type": "bludgeoning", "first_die": first, "dice": 2, "sides": 8, "bonus": 2},
        {"damage_type": "fire", "first_die": first + 2, "dice": 2, "sides": 4, "bonus": 1},
    ]
    assert damage["damage_parts"] == [
        {"damage_type": "bludgeoning", "pool": 7, "damage": 3 if saved else 7},
        {"damage_type": "fire", "pool": 4, "damage": 1 if saved else 2},
    ]
    hazard = result["details"]["hazard_events"][-1]
    assert hazard["trigger"] == ("cast" if casting else "turn-start")
    assert hazard["damage"] == damage["amount"] == (4 if saved else 9)
    assert restraint["active"] == (not saved) and restraint["applied"] == (casting and not saved)


def switch_revisions(save, alternate, saved):
    # Begin on the alternate build. Use the same slot level, target and square
    # for the subsequent replacement under shipped rules.
    faces = (2, 3, 1, 2)
    cast = ("cast", "black-tentacles@5 8,4", 20 if saved else 1, *faces)
    trigger = ("end-turn", "", *((20,) if saved else ()), *faces)
    cost = [0, 0, 0, 0, -1, 0, 0, 0, 0]
    with patch.object(smoke, "BIN", alternate):
        start_caster(save, 11)
        add_mage(save, 8)
        smoke.run("npc-defense", save, "mage", "fire", "resistance")
        original = spell_result(save, "original", *cast)
    check_custom_hit(original, saved, casting=True)
    assert original["details"]["spell_slot_deltas"] == cost
    damage = 4 if saved else 9
    profile = active_area(save, 99 - damage, not saved)
    assert profile["rule_pool_per_slot"] == profile["rule_second_pool_per_slot"] == 1

    before = durable(save)
    error = play(save, "trigger", *trigger[:2], "--dice", *map(str, trigger[2:-1]), fail=True)
    assert "Missing a manual d4" in error and durable(save) == before
    hit = spell_result(save, "trigger", *trigger)
    check_custom_hit(hit, saved, casting=False)
    assert hit["details"]["spell_slot_deltas"] == [0] * 9
    hp = 99 - 2 * damage
    assert active_area(save, hp, not saved) == profile

    spell_result(save, "wait", "enemy-turn", "", *(() if saved else (1,)))
    dice = (20,) if saved else (1, 2, 3, 1)
    fresh = spell_result(save, "replace", *cast[:2], *dice)
    assert fresh["details"]["spell_slot_deltas"] == cost
    assert [r["sides"] for r in fresh["rolls"]] == ([20] if saved else [20, 6, 6, 6])
    assert fresh["details"]["hazard_events"][-1]["damage"] == (0 if saved else 6)
    hp -= 0 if saved else 6
    new_profile = active_area(save, hp, not saved)
    assert new_profile["rule_pool_count"] == 3 and new_profile["rule_second_pool_count"] == 0

    # Reopen under the alternate build. The replacement still follows the
    # shipped guard and dice. Historical commands cannot reattach old effects.
    with patch.object(smoke, "BIN", alternate):
        again = spell_result(save, "again", "end-turn", "", *((20,) if saved else (2, 3, 1)))
        assert [r["sides"] for r in again["rolls"]] == ([20] if saved else [6, 6, 6])
        assert again["details"]["spell_slot_deltas"] == [0] * 9
        assert active_area(save, hp - (0 if saved else 6), not saved) == new_profile
        before = durable(save)
        for receipt, request in ((original, cast), (hit, trigger)):
            assert spell_result(save, receipt["id"], *request) == {**receipt, "replayed": True}
        error = play(save, "trigger", *trigger[:2], "--dice", *map(str, trigger[2:-1]), "1", fail=True)
        assert "already belongs to a different action" in error
        assert durable(save) == before


def check_tentacle_revision(folder, alternate):
    # Default turns separate the cast and turn-start trigger into distinct commands.
    with patch.dict(os.environ):
        os.environ.pop("TREEDALE_TURN_MODE", None)
        switch_revisions(folder / "tentacles-held.sqlite", alternate, saved=False)
        switch_revisions(folder / "tentacles-saved.sqlite", alternate, saved=True)
    print("Black Tentacles held damage, save policy and replay across revisions passed.")
