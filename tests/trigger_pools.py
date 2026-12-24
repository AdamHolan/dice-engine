"""Check the same trigger pool boundaries in compiled content and saved areas."""

import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

from effect_identity import durable
from hazards import add_mage
from healing import spell_result
from spell_slots import start_caster
from willowbank import play


NATIVE = Path(__file__).resolve().parents[1]


def compile_profile(folder, slug, primary, secondary, error=None):
    document = json.loads((NATIVE / "data/rule-pilot.json").read_text())
    rule = next(r for r in document["definitions"] if r["id"] == slug)
    if primary:
        rule["pool"] = primary
    else:
        del rule["pool"]
    if secondary:
        rule.update(second_pool=secondary, second_damage_type="fire")
    source = folder / "trigger.json"
    source.write_text(json.dumps(document))
    result = subprocess.run([sys.executable, NATIVE / "tools/compile_rules.py", source, folder / "trigger.inc"],
                            capture_output=True, text=True)
    if error:
        assert result.returncode and f"{slug}: {error}" in result.stderr, result.stderr
    else:
        assert result.returncode == 0, result.stderr


def set_profile(save, level, primary, secondary):
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_cloud SET level=?, rule_pool_base_level=?, rule_pool_count=?, "
                   "rule_pool_sides=?, rule_pool_per_slot=?, rule_second_pool_count=?, "
                   "rule_second_pool_sides=?, rule_second_pool_per_slot=?, rule_second_damage_type=?",
                   (level, primary.get("base_level", 0), primary.get("count", 0), primary.get("sides", 0),
                    primary.get("per_slot", 0), secondary.get("count", 0), secondary.get("sides", 0),
                    secondary.get("per_slot", 0), 3 if secondary else 0))


def group_counts(hit):
    pool, = [e for e in hit["details"]["rule_events"] if e["type"] == "damage-pool-rolled"]
    return [group["dice"] for group in pool["pool_groups"]]


def check_spell(folder, slug, minimum, dice, sides, x, aim, action, save_faces):
    save = folder / f"{slug}.sqlite"
    start_caster(save, 11)
    add_mage(save, x)
    cast = ("cast", f"{slug} {aim}", 1, *([1] * dice))
    original = spell_result(save, "original", *cast)

    # At the minimum each valid group resolves to exactly one die. Moving
    # the base above the minimum is legal, even with different scaling rates.
    primary = dict(base_level=minimum + 2, count=3, sides=sides, per_slot=1)
    secondary = dict(count=5, sides=4, per_slot=2)
    cap = dict(base_level=5, count=8, sides=sides, per_slot=6)
    extra = dict(count=8, sides=4, per_slot=6)
    for first, second, error in (
        (dict(primary, count=1), {}, "trigger pool needs at least one die"),
        (dict(primary, count=2), secondary, "trigger pool needs at least one die"),
        (primary, dict(secondary, count=3), "second_pool needs at least one die"),
        (primary, dict(secondary, count=4), "second_pool needs at least one die"),
        (cap, dict(extra, count=9), "combined trigger pools exceed"),
        ({}, secondary, "second_pool requires a trigger pool"),
        (dict(primary, sides=1), {}, "trigger pool needs bounded"),
        (primary, dict(secondary, sides=1), "second_pool needs bounded"),
        (dict(primary, count=0), {}, "trigger pool needs bounded"),
        (primary, dict(secondary, count=0), "second_pool needs bounded"),
    ):
        compile_profile(folder, slug, first, second, error)
        # A high slot can hide invalid lower counts. Retry the same ID after correction.
        for level in (minimum, 9):
            set_profile(save, level, first, second)
            before = durable(save)
            message = play(save, "trigger", action, "", "--dice", "1", fail=True)
            assert "saved area trigger pool" in message, message
            assert spell_result(save, "original", *cast) == {**original, "replayed": True}
            assert durable(save) == before

    # Running at slot nine takes 64 damage faces plus a save for Plague.
    # Exercise the full 64 on the held turn and the same profile at five for Plague.
    for label, first, second, level, counts in (
        ("fallback", {}, {}, minimum, [dice]),
        ("cap", cap, extra, minimum if save_faces else 9, [8, 8] if save_faces else [32, 32]),
    ):
        compile_profile(folder, slug, first, second)
        copy = folder / f"{slug}-{label}.sqlite"
        with sqlite3.connect(save) as source, sqlite3.connect(copy) as target:
            source.backup(target)
        set_profile(copy, level, first, second)
        hit = spell_result(copy, "trigger", action, "", *save_faces, *([1] * sum(counts)))
        assert group_counts(hit) == counts
        assert hit["details"]["hazard_events"][-1]["damage"] == sum(counts)

    compile_profile(folder, slug, primary, secondary)
    set_profile(save, minimum, primary, secondary)
    trigger = (action, "", *save_faces, 2, 3)
    hit = spell_result(save, "trigger", *trigger)
    assert [roll["sides"] for roll in hit["rolls"]] == [20] * len(save_faces) + [sides, 4]
    assert hit["details"]["spell_slot_deltas"] == [0] * 9
    assert group_counts(hit) == [1, 1]
    assert hit["details"]["hazard_events"][-1]["damage"] == 5
    before = durable(save)
    assert spell_result(save, "trigger", *trigger) == {**hit, "replayed": True}
    assert durable(save) == before


def check_trigger_pools(folder):
    with patch.dict(os.environ):
        os.environ.pop("TREEDALE_TURN_MODE", None)
        check_spell(folder, "black-tentacles", 4, 3, 6, 8, "8,4", "end-turn", ())
        os.environ["TREEDALE_TURN_MODE"] = "classic"
        check_spell(folder, "insect-plague", 5, 4, 10, 9, "11,4", "enemy-turn", (1,))
    print("Trigger pool compilation, restored slot bounds, rollback and replay passed.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-trigger-pools-") as directory:
        check_trigger_pools(Path(directory))
