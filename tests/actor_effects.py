"""Exercise lineage, spell load, concentration, and fixed-dice checks."""

import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

from smoke import BUNDLE, PACK, run
from willowbank import play, remove_effects_schema


BULL = "enhance-ability bulls-strength"
ENLARGE = "enlarge-reduce enlarge"
REDUCE = "enlarge-reduce reduce"


def caster(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Test worker", "5", "10", "14", "18", "16", "12", "10")
    play(save, "start", "start", "caster")


def limits(save):
    text = run("load", save)
    capacity = float(re.search(r"Carrying [\d.]+ / ([\d.]+) lb", text)[1])
    same = re.search(r"Lift, push or drag up to ([\d.]+) lb", text)
    if same:
        lift = push = float(same[1])
    else:
        lift = float(re.search(r"Lift up to ([\d.]+) lb", text)[1])
        push = float(re.search(r"Push or drag up to ([\d.]+) lb", text)[1])
    return [capacity, lift, push]


def lineage(save):
    caster(save)
    results = {}
    for ref, species, size, want in [
        ("base", "none", "medium", [150, 300, 300]),
        ("goliath", "goliath", "medium", [300, 600, 600]),
        ("firbolg", "firbolg", "medium", [300, 600, 600]),
        ("bugbear", "bugbear", "medium", [300, 600, 600]),
        ("orc", "orc", "medium", [300, 600, 600]),
        ("centaur", "centaur", "medium", [300, 300, 600]),
        ("small-orc", "orc", "small", [150, 300, 300]),
        ("tiny-firbolg", "firbolg", "tiny", [150, 300, 300]),
        ("gargantuan-goliath", "goliath", "gargantuan", [1200, 2400, 2400]),
    ]:
        play(save, ref + "-species", "species", species)
        play(save, ref + "-size", "carry-size", size)
        results[ref] = limits(save)
        assert results[ref] == want
    play(save, "medium", "carry-size", "medium")
    play(save, "equine", "species", "centaur")
    assert "at most 300.00 lb" in play(save, "lift", "lift", "400", fail=True)
    assert "5 feet" in play(save, "drag", "drag", "400")
    assert "at most 600.00 lb" in play(save, "push", "push", "601", fail=True)
    assert "Species centaur" in run("actor", save, "worker")
    return results


def stacked_spell(save):
    caster(save)
    play(save, "lineage", "species", "goliath")
    belt = "Belt of Hill Giant Strength"
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "belt", "grant-item", belt)
    play(save, "equip", "equip", belt)
    play(save, "attune", "attune", belt)
    play(save, "rest", "short-rest")
    assert limits(save) == [630, 1260, 1260]
    assert "used 0 of the 1" in play(save, "invalid", "cast", BULL, "--dice", "1", fail=True)
    assert "Second-level slots: 3" in run("look", save)
    play(save, "bull", "cast", BULL)
    assert "(replayed)" in play(save, "bull", "cast", BULL)
    assert "Second-level slots: 2" in run("look", save)
    assert "Concentrating on Enhance Ability (Bull's Strength)" in run("look", save)
    assert "HP 10/10  AC 12" in run("look", save)
    assert limits(save) == [1260, 2520, 2520]
    assert "kept 15 +5 = 20" in run("check", save, "buffed", "worker", "athletics", "20", "--dice", "4", "15")
    assert "10 +5 +5 = 20" in run("check", save, "passive", "worker", "athletics", "20", "--passive")
    assert "10 +5 = 15" in run("check", save, "opposed", "worker", "athletics", "20",
                                "--disadvantage", "--dice", "10")
    assert "10 +2" in run("check", save, "dex", "worker", "acrobatics", "10", "--dice", "10")

    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "load", "grant-item", "Heavy slab|||||700")
    for i in range(5):
        play(save, f"wait-{i}", "wait", "10")
    play(save, "wait-nine", "wait", "9")
    assert limits(save)[0] == 1260
    play(save, "last-minute", "wait", "1")
    assert limits(save) == [630, 1260, 1260]
    assert "Speed 5 ft" in run("load", save)
    assert "Concentrating" not in run("look", save)
    assert "(replayed)" in run("check", save, "buffed", "worker", "athletics", "20", "--dice", "4", "15")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        assert "can carry 630.00 lb" in play(save, "over", "trade-buy", "Torch", fail=True)

    play(save, "enlarge", "cast", ENLARGE)
    assert limits(save)[0] == 1260
    play(save, "shield", "cast", "shield-of-faith")
    assert limits(save)[0] == 630
    assert "Concentrating on Shield of Faith" in run("look", save)
    assert "AC 14" in run("look", save)
    play(save, "end", "end-concentration")
    assert "AC 12" in run("look", save)


def timed_size(save, mode):
    caster(save)
    play(save, "tiny-before", "carry-size", "small" if mode == "reduce" else "medium")
    play(save, "spell", "cast", REDUCE if mode == "reduce" else ENLARGE)
    reduced = mode == "reduce"
    capacity = limits(save)[0]
    assert capacity == (75 if reduced else 300)
    check = run("check", save, "physical", "worker", "athletics", "10", "--dice", "4", "15")
    kept = int(re.search(r"kept (\d+)", check)[1])
    assert kept == (4 if reduced else 15)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "3")
    attack = play(save, "staff", "attack", "watch", "--dice", "16", "3", "4")
    damage = int(re.search(r"hits for (\d+) damage", attack)[1])
    assert damage == (1 if reduced else 7)
    play(save, "end", "end-concentration")
    assert limits(save)[0] == 150
    assert "Concentrating" not in run("look", save)
    return {"kept": kept, "damage": damage}


def combat_loss(save):
    caster(save)
    play(save, "bull", "cast", BULL)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "ballast", "grant-item", "Ballast|||||180")
    run("npc-add", save, "wizard", "Visiting Wizard", "Willowbank", "archmage", "99", "1", "1")
    play(save, "challenge", "fight", "wizard", "--dice", "18", "3")
    assert "30 ft left" in run("look", save)
    play(save, "wait", "end-turn")
    assert "Concentration breaks" in play(save, "missiles", "enemy-cast", "magic-missile",
                                           "--dice", "1", "1", "1", "1")
    assert "5 ft left" in run("look", save)
    assert "remaining movement" in play(save, "too-far", "step", "3,6", fail=True)
    assert "Counterspell" in play(save, "countered", "cast", ENLARGE)
    assert "Concentrating" not in run("look", save)
    assert "Second-level slots: 1" in run("look", save)


def expire_in_combat(save):
    caster(save)
    play(save, "enlarge", "cast", ENLARGE)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "ballast", "grant-item", "Ballast|||||180")
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "3")
    for i in range(10):
        assert "30 ft left" in run("look", save)
        play(save, f"pass-{i}", "end-turn")
        play(save, f"miss-{i}", "enemy-melee", "--dice", "1")
    view = run("look", save)
    assert "Concentrating" not in view and "5 ft left" in view
    assert limits(save)[0] == 150


def migration(save):
    caster(save)
    play(save, "shield", "cast", "shield-of-faith")
    with sqlite3.connect(save) as db:
        remove_effects_schema(db)
        db.execute("PRAGMA user_version=16")
    assert "Concentrating on Shield of Faith" in run("look", save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-actor-effects-") as directory:
        root = Path(directory)
        sizes = lineage(root / "lineage.sqlite")
        stacked_spell(root / "stacked.sqlite")
        enlarge = timed_size(root / "enlarge.sqlite", "enlarge")
        reduce = timed_size(root / "reduce.sqlite", "reduce")
        combat_loss(root / "combat.sqlite")
        expire_in_combat(root / "expiry.sqlite")
        migration(root / "migration.sqlite")
        if "--reference" in sys.argv[2:]:
            result = subprocess.run(["node", Path(__file__).with_name("actor-effects-reference.mjs")],
                                    capture_output=True, text=True, timeout=60)
            assert result.returncode == 0, (result.stdout, result.stderr)
            marker = "ACTOR_EFFECTS_TRACE "
            expected, = [json.loads(line[len(marker):]) for line in result.stdout.splitlines() if line.startswith(marker)]
            assert expected == {"sizes": sizes, "enlarge": enlarge, "reduce": reduce}, expected
            print("OGM and C matched nine species/size limits and two fixed-dice spell cases.")
    print("Species, load modifiers, spell slots, concentration and save migration passed.")
