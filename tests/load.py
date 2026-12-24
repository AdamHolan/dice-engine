"""Exercise load, purchases, movement and dice through the C client."""

import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

from encounters import create
from smoke import PACK, run
from willowbank import play, remove_load_schema, start


def pack_and_upgrade(save, folder):
    start(save, strength="10")
    with sqlite3.connect(save) as db:
        remove_load_schema(db)
        db.execute("PRAGMA user_version=14")
    assert "Carrying 7.04 / 150.00 lb" in run("load", save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []
        assert db.execute("SELECT tracking FROM ammo_rules").fetchone() == (1,)
    backup, = folder.glob(save.name + ".v14-backup.*")
    with sqlite3.connect(backup.as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (14,)

    pack = folder / "old-content.sqlite"
    with sqlite3.connect(PACK.as_uri() + "?mode=ro", uri=True) as upstream, sqlite3.connect(pack) as db:
        upstream.backup(db)
        db.execute("UPDATE items SET weight=14 WHERE name='Dart'")
        db.execute("""UPDATE items SET data_json=json_set(data_json,'$.weight','1 1/2 kg')
                      WHERE name='Hourglass'""")

    with patch.dict(os.environ, {"TREEDALE_PACK": str(pack)}):
        play(save, "darts", "grant-item", "Dart|4")
        play(save, "hourglass", "grant-item", "Hourglass")
        play(save, "armor", "grant-item", "+1 Leather")
        play(save, "dwarven", "grant-item", "Dwarven Plate")
        play(save, "bolts", "grant-item", "Crossbow Bolts (20)")
    play(save, "mystery", "grant-unidentified", "Wrapped stone|2|¼")
    play(save, "opaque", "grant-unidentified", "Plate")
    with patch.dict(os.environ, {"TREEDALE_PACK": ""}):
        weight = run("load", save)
    for line in ("4 x Dart  1.00 lb", "1 x Hourglass  3.31 lb", "1 x +1 Leather  10.00 lb",
                 "1 x Dwarven Plate  65.00 lb",
                 "20 x Crossbow Bolts  1.50 lb", "2 x Wrapped stone  0.50 lb", "1 x Plate  unknown weight",
                 "Unknown weight for 1 stack"):
        assert line in weight, weight
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "reveal", "reveal-item", "Wrapped stone|Polished granite")
        play(save, "tools", "grant-item", "Block and Tackle")
    assert "2 x Polished granite  0.50 lb" in run("load", save)
    play(save, "size", "carry-size", "tiny")
    assert " / 75.00 lb" in run("load", save)
    assert "5 feet" in play(save, "drag", "drag", "85")
    assert "hoist 500.00 lb" in play(save, "hoist", "lift", "500")
    assert "at most 600.00 lb" in play(save, "hoist-fail", "lift", "1,000 lb", fail=True)
    assert "at most 150.00 lb" in play(save, "push-fail", "push", "151", fail=True)


def purchase(save):
    start(save, strength="10")
    play(save, "funds", "coins", "+1 gp")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "ballast", "grant-item", "Ballast|||||142.6")
    for ident, place in [("road", "South Road"), ("gate", "Treedale South Gate"), ("market", "Gate Market")]:
        play(save, ident, "move", place)
    purse = run("look", save)
    stock = run("shops", save)
    gear = run("inventory", save)
    # Paying 2 cp with this purse takes the weight of two coins away, then adds the 1 lb torch.
    assert "would be carrying 150.62 lb" in play(save, "over", "buy", "orren torch", fail=True)
    assert run("look", save) == purse and run("shops", save) == stock and run("inventory", save) == gear
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        assert "would be carrying" in play(save, "over-trade", "trade-buy", "Torch", fail=True)
    play(save, "drop", "remove-item", "Ballast")
    assert "buy 1 x Torch" in play(save, "over", "buy", "orren torch")
    assert "(replayed)" in play(save, "over", "buy", "orren torch")


def fight(save):
    create(save)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "ballast", "grant-item", "Ballast|||||134")
    play(save, "variant", "encumbrance", "on")
    assert "Speed 10 ft" in run("load", save)
    assert "[15, 4] kept 4" in run("check", save, "physical", "worker", "athletics", "10", "--dice", "15", "4")
    assert "15 +3" in run("check", save, "mental", "worker", "perception", "10", "--dice", "15")
    assert "15 +2" in run("check", save, "cancel", "worker", "stealth", "10", "--advantage", "--dice", "15")
    assert "10 +2 -5" in run("check", save, "passive", "worker", "stealth", "10", "--passive")
    run("npc-add", save, "wizard", "Visiting Wizard", "Willowbank", "archmage", "99", "1", "0")
    assert "Initiative 14 to 5" in play(save, "engage", "fight", "wizard", "--dice", "18", "12", "3")
    assert "10 ft left" in run("look", save)
    assert "remaining movement" in play(save, "too-far", "step", "3,7", fail=True)
    play(save, "ward", "cast", "shield-of-faith")
    assert "attack 7 misses" in play(save, "miss", "shoot", "wizard", "--dice", "18", "3")
    assert "19 x Arrows  0.95 lb" in run("load", save)
    request = ("enemy-cast", "magic-missile", "--dice", "1", "1", "1", "17")
    assert "Missing a manual d20" in play(save, "short", *request, fail=True)
    assert "Concentration breaks (7 against DC 10)" in play(save, "returns-fire", *request, "3")
    assert "10 ft left" in run("look", save)


def compare_reference(save):
    result = subprocess.run(["node", Path(__file__).with_name("load-reference.mjs")],
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, (result.stdout, result.stderr)
    marker = "LOAD_TRACE "
    outcomes, = [json.loads(line[len(marker):]) for line in result.stdout.splitlines() if line.startswith(marker)]
    start(save, strength="10")
    for n, row in enumerate(outcomes["trace"]):
        with sqlite3.connect(save) as db:
            db.execute("DELETE FROM inventory")
            db.execute("INSERT INTO inventory(name,quantity,weight_lb) VALUES ('Ballast',1,?)", (row["weight"],))
            db.execute("UPDATE play_state SET copper=?", (row["copper"],))
        play(save, f"variant-{n}", "encumbrance", "on" if row["variant"] else "off")
        current = run("load", save)
        found = re.search(r"Carrying (\d+\.\d+) / (\d+\.\d+) lb\..* Speed (\d+) ft", current)
        assert found and tuple(map(float, found.groups())) == (row["load"], row["capacity"], row["speed"]), row
        assert ("Disadvantage" in current) == row["disadvantage"]
    with sqlite3.connect(save) as db:
        db.execute("DELETE FROM inventory")
        db.execute("INSERT INTO inventory(name,quantity,weight_lb) VALUES ('Crate',1,149)")
        db.execute("UPDATE play_state SET copper=0")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        for row in outcomes["grants"]:
            play(save, "grant-" + row["item"].lower(), "grant-item", row["item"], fail=not row["accepted"])
            assert f"Carrying {row['load']:.2f} / 150.00 lb" in run("load", save)
            with sqlite3.connect(save) as db:
                assert db.execute("SELECT name,quantity FROM inventory ORDER BY id").fetchall() == [
                    tuple(item) for item in row["equipment"]
                ]
    print(f"{len(outcomes['trace']) + len(outcomes['grants'])} OGM-to-C load and grant cases matched.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-load-") as directory:
        folder = Path(directory)
        pack_and_upgrade(folder / "pack.sqlite", folder)
        purchase(folder / "market.sqlite")
        fight(folder / "fight.sqlite")
        if "--reference" in sys.argv[2:]:
            compare_reference(folder / "reference.sqlite")
    print("Weight, load migration, purchase rollback, lift limits and encumbered combat passed.")
