"""Unidentified inventory rows, GM reveals, and explicit appraisal."""

import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

from smoke import PACK, run
from willowbank import play, remove_inventory_schema, start


def mystery_and_reveal(save):
    start(save)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "known", "grant-item", "Silver Ring|2|25 gp")
        play(save, "stone", "grant-unidentified", "A red stone")
        play(save, "ring", "grant-unidentified", "Silver Ring")
        sheet = run("inventory", save)
        assert "2 x Silver Ring [worth 2500 cp each]" in sheet
        assert "1 x Silver Ring [unidentified]" in sheet and "1 x A red stone [unidentified]" in sheet
        assert "Ruby" not in sheet and "Ruby" not in run("journal", save)
        assert "unidentified" in play(save, "cannot-quote", "appraise", "A red stone", fail=True)
        assert "unidentified" in play(save, "cannot-sell", "trade-sell", "A red stone|1|1 gp", fail=True)
        with sqlite3.connect(save) as db:
            hidden, = db.execute("SELECT id FROM inventory WHERE name='A red stone'").fetchone()
            assert db.execute("SELECT catalog_name,worth,treasure FROM inventory WHERE id=?", (hidden,)).fetchone() == ("", 0, 0)
        rings = play(save, "reveal-ring", "reveal-item", "Silver Ring|Ring of Protection")
        assert "Silver Ring is identified as Ring of Protection" in rings
        assert "do not carry an unidentified item" in play(save, "only-known-left", "reveal-item",
                                                         "Silver Ring|Other Ring", fail=True)
        assert "catalog sets its price" in play(save, "bad-reveal", "reveal-item",
                                               "A red stone|Cloak of Protection|9000 gp", fail=True)
        assert "A red stone [unidentified]" in run("inventory", save)
        args = ("reveal-item", "A red stone|Ruby|1000 gp|gem")
        assert "identified as Ruby" in play(save, "reveal-stone", *args)
        assert "(replayed)" in play(save, "reveal-stone", *args)
        assert "ordinary resale value of 100000 cp" in play(save, "ruby-worth", "appraise", "Ruby")
        assert "2 x Silver Ring [worth 2500 cp each]" in run("inventory", save)
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT id,worth,unidentified FROM inventory WHERE name='Ruby'").fetchone() == (hidden, 100000, 0)
        assert "for 100000 cp" in play(save, "sell-revealed", "trade-sell", "Ruby|1|5 gp")
        assert "give up 2 x Silver Ring" in play(save, "remove-ring", "remove-item", "Silver Ring|9")
        assert "Silver Ring" not in run("inventory", save)


def old_rows_and_caps(save):
    start(save)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "plain", "grant-item", "Silver Ring|2|25 gp")
    with sqlite3.connect(save) as db:
        remove_inventory_schema(db)
        db.execute("PRAGMA user_version=12")
        rows = db.execute("SELECT rowid,name,quantity,worth FROM inventory ORDER BY rowid").fetchall()
    assert "2 x Silver Ring [worth 2500 cp each]" in run("inventory", save)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT id,name,quantity,worth FROM inventory ORDER BY id").fetchall() == rows
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
    for i in range(10):
        play(save, f"stack-{i}", "grant-unidentified", "Sealed envelope|99")
    play(save, "fill-stack", "grant-unidentified", "sealed envelope|9")
    assert "999 x Sealed envelope [unidentified]" in run("inventory", save)
    assert "999 items per stack" in play(save, "overflow", "grant-unidentified", "Sealed envelope", fail=True)
    with sqlite3.connect(save) as db:
        stock = [(f"Dummy item {i}", 1) for i in range(55)]
        db.executemany("INSERT INTO inventory(name,quantity) VALUES (?,?)", stock)
    assert "60 stacks" in play(save, "too-many", "grant-unidentified", "Unknown packet", fail=True)
    assert "give up 1" in play(save, "make-room", "remove-item", "Dummy item 0")
    assert "receive 1 x Unknown packet" in play(save, "now-room", "grant-unidentified", "Unknown packet")


def hidden_goods_at_market(save):
    start(save)
    play(save, "road", "move", "South Road")
    play(save, "gate", "move", "Treedale South Gate")
    play(save, "market", "move", "Gate Market")
    play(save, "mystery", "grant-unidentified", "Torch")
    shops = run("shops", save)
    view = run("look", save)
    assert "Appraise the unidentified item" in play(save, "blocked", "sell", "orren torch", fail=True)
    assert run("shops", save) == shops and run("look", save) == view
    play(save, "buy", "buy", "orren torch")
    assert run("inventory", save).count("1 x Torch") == 2
    play(save, "sale", "sell", "orren torch")
    assert "1 x Torch [unidentified]" in run("inventory", save)


def compare_reference(save):
    result = subprocess.run(
        ["node", Path(__file__).with_name("inventory-reference.mjs")],
        capture_output=True, text=True, timeout=60,
    )
    assert result.returncode == 0, (result.stdout, result.stderr)
    marker = "INVENTORY_TRACE "
    trace, = [json.loads(line[len(marker):]) for line in result.stdout.splitlines() if line.startswith(marker)]
    start(save)
    with sqlite3.connect(save) as db:
        db.execute("DELETE FROM inventory")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        for index, outcome in enumerate(trace):
            play(save, f"inventory-{index}", *outcome["native"], fail=not outcome["accepted"])
            with sqlite3.connect(save) as db:
                actual = db.execute("SELECT name,quantity,unidentified,worth FROM inventory ORDER BY id").fetchall()
            assert actual == list(map(tuple, outcome["equipment"])), (index, actual, outcome)
    print(f"{len(trace)} OGM-to-C inventory operations matched on acceptance and saved items.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-inventory-") as directory:
        folder = Path(directory)
        mystery_and_reveal(folder / "mystery.sqlite")
        old_rows_and_caps(folder / "migrated.sqlite")
        hidden_goods_at_market(folder / "market.sqlite")
        if "--reference" in sys.argv[2:]:
            compare_reference(folder / "reference.sqlite")
    print("Unidentified items, reveals, appraisal, stack caps and inventory migration passed.")
