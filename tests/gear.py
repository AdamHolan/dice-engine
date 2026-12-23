"""Exercise equipment, pending attunement, and the shared ability score."""

import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

from smoke import PACK, run
from willowbank import play, remove_gear_schema, start


HILL = "Belt of Hill Giant Strength"
FROST = "Belt of Frost Giant Strength"
CLOUD = "Belt of Cloud Giant Strength"
STORM = "Belt of Storm Giant Strength"


def grant(save, *items):
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        for i, item in enumerate(items):
            play(save, f"belt-{i}", "grant-item", item)


def reading(save, suffix, *, attack=False):
    abilities = run("actor", save, "worker")
    load = run("load", save)
    athletics = run("check", save, f"athletics-{suffix}", "worker", "athletics", "15", "--dice", "10")
    result = {
        "strength": int(re.search(r"STR (\d+)", abilities)[1]),
        "capacity": float(re.search(r" / (\d+\.\d+) lb", load)[1]),
        "athletics": int(re.search(r" = (\d+)", athletics)[1]),
    }
    if attack:
        npc = f"mage-{suffix}"
        run("npc-add", save, npc, "Test mage", "Willowbank", "archmage", "5", "0", "0")
        play(save, f"fight-{suffix}", "fight", npc, "--dice", "18", "3")
        blow = play(save, f"attack-{suffix}", "attack", npc, "--dice", "16", "6")
        match = re.search(r"attack (\d+) hits for (\d+) damage", blow)
        assert match, blow
        assert "The NPC dies" in blow
        result.update(attack=int(match[1]), damage=int(match[2]))
    return result


def lifecycle(save):
    start(save, strength="8")
    grant(save, HILL)
    base = {"strength": 8, "capacity": 120, "athletics": 9, "attack": 17, "damage": 5}
    boosted = {"strength": 21, "capacity": 315, "athletics": 15, "attack": 23, "damage": 11}
    before = reading(save, "base", attack=True)
    assert before == base
    assert "put on" in play(save, "equip", "equip", HILL)
    assert "STR 8" in run("actor", save, "worker")
    assert "used 0 of the 1" in play(save, "bad-attune", "attune", HILL, "--dice", "1", fail=True)
    assert "[equipped]\n" in run("inventory", save)
    assert "Finish a rest" in play(save, "pending", "attune", HILL)
    assert "[equipped] [attuning at next rest]" in run("inventory", save)
    assert "STR 8" in run("actor", save, "worker")
    clock = run("look", save)
    assert "used 0 of the 1" in play(save, "rest-bad", "short-rest", "--dice", "1", fail=True)
    assert run("look", save) == clock
    assert "[attuning at next rest]" in run("inventory", save)
    assert "complete 1 attunement" in play(save, "rest", "short-rest")
    assert "(replayed)" in play(save, "rest", "short-rest")
    assert "[equipped] [attuned]" in run("inventory", save)
    worn = reading(save, "belt", attack=True)
    assert worn == boosted
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT str FROM actor WHERE id='worker'").fetchone() == (8,)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        # Preserve the larger pack when the belt comes off. Capacity must
        # recalculate before the next attempt to add weight.
        assert "receive" in play(save, "crate", "grant-item", "Heavy crate|||||125")
    assert "take off" in play(save, "off", "unequip", HILL)
    assert "[attuned]" in run("inventory", save) and "[equipped]" not in run("inventory", save)
    assert "Over carrying capacity" in run("load", save)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        assert "can carry 120.00 lb" in play(save, "over", "grant-item", "Torch", fail=True)
    play(save, "discard", "remove-item", "Heavy crate")
    stowed = reading(save, "off", attack=True)
    assert stowed == base
    # A previously journaled check still reports its original score.
    replay = run("check", save, "athletics-belt", "worker", "athletics", "15", "--dice", "10")
    assert "= 15  success (replayed)" in replay
    play(save, "reequip", "equip", HILL)
    assert "STR 21" in run("actor", save, "worker")
    play(save, "unattune", "unattune", HILL)
    assert "STR 8" in run("actor", save, "worker")
    play(save, "new-attune", "attune", HILL)
    assert "complete 1 attunement" in play(save, "long", "long-rest")
    assert "STR 21" in run("actor", save, "worker")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "sale", "trade-sell", HILL + "|1|50 gp")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM actor_equipment").fetchone() == (0,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []
    assert "STR 8" in run("actor", save, "worker")
    return {"base": before, "worn": worn, "stowed": stowed}


def slots_and_upgrade(save):
    start(save, strength="24")
    grant(save, HILL + "|2", "Weathered belt||||" + HILL, FROST, CLOUD, STORM)
    with sqlite3.connect(save) as db:
        remove_gear_schema(db)
        db.execute("PRAGMA user_version=15")
    assert "STR 24" in run("actor", save, "worker")
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT count(*) FROM actor_equipment").fetchone() == (0,)
    play(save, "mystery", "grant-unidentified", "Belt of Stone Giant Strength")
    assert "Identify that item" in play(save, "hidden", "attune", "Belt of Stone Giant Strength", fail=True)
    play(save, "attune-hill", "attune", HILL)
    assert "only one copy" in play(save, "duplicate", "attune", "Weathered belt", fail=True)
    play(save, "attune-frost", "attune", FROST)
    play(save, "attune-cloud", "attune", CLOUD)
    assert "three attunement slots" in play(save, "attune-storm", "attune", STORM, fail=True)
    play(save, "cancel-frost", "unattune", FROST)
    play(save, "attune-storm", "attune", STORM)
    play(save, "equip-hill", "equip", HILL)
    assert "wearing first" in play(save, "second-belt", "equip", STORM, fail=True)
    assert "complete 3 attunements" in play(save, "rest", "short-rest")
    assert "STR 24" in run("actor", save, "worker")
    # Removing one from a stack of two keeps the actor's copy in the stack.
    play(save, "drop-spare", "remove-item", HILL)
    assert f"1 x {HILL} [equipped] [attuned]" in run("inventory", save)
    play(save, "take-off", "unequip", HILL)
    play(save, "equip-storm", "equip", STORM)
    assert "STR 29" in run("actor", save, "worker")
    play(save, "remove-storm", "remove-item", STORM)
    assert "STR 24" in run("actor", save, "worker")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-gear-") as directory:
        root = Path(directory)
        outcomes = lifecycle(root / "lifecycle.sqlite")
        slots_and_upgrade(root / "slots.sqlite")
        if "--reference" in sys.argv[2:]:
            result = subprocess.run(["node", Path(__file__).with_name("gear-reference.mjs")],
                                    capture_output=True, text=True, timeout=60)
            assert result.returncode == 0, (result.stdout, result.stderr)
            marker = "GEAR_TRACE "
            expected, = [json.loads(line[len(marker):]) for line in result.stdout.splitlines() if line.startswith(marker)]
            assert outcomes == expected, (outcomes, expected)
            print("OGM and C matched capacity, Athletics, and fixed-dice melee before, during, and after wearing the belt.")
    print("Equipment, rest attunement, slot limits, effects, rollback and save migration passed.")
