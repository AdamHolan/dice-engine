"""Native versions of the OGM price and purchase fixtures."""

import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

from smoke import PACK, run
from willowbank import play, remove_economy_schema, start


def prices():
    fixtures = {
        "Longsword": 1500, "Longsword (1 gp)": 1500, "Longsword +1": 50000,
        "+1 Plate": 500000, "+3 Plate": 0, "Shield +2": 500000,
        "Cloak of Protection": 50000, "Potion of Climbing": 5000,
        "Ring of Regeneration": 5000000, "Orb of Dragonkind": 0,
        "Spell Scroll (Fireball)": 25000, "Spell Scroll (1st level)": 5000, "Spell Scroll": 0,
    }
    for item, cp in fixtures.items():
        quote = run("price", PACK, item)
        assert (f"List price {cp} cp" if cp else "No catalog list price") in quote, (item, quote)


def trade(save):
    start(save)
    with sqlite3.connect(save) as db:
        remove_economy_schema(db)
        db.execute("PRAGMA user_version=11")
        db.execute("UPDATE play_state SET copper=2000")
    assert "Shortbow" in run("inventory", save)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        assert "for 1500 cp" in play(save, "priced", "trade-buy", "Longsword|1|1 gp")
        assert "(replayed)" in play(save, "priced", "trade-buy", "Longsword|1|1 gp")
        assert "cannot afford" in play(save, "too-poor", "trade-buy", "Longsword", fail=True)
        assert "do not have" in play(save, "oversell", "trade-sell", "Longsword|2|999 gp", fail=True)
        assert "for 750 cp" in play(save, "sell-priced", "trade-sell", "longsword|1|999 gp")
        assert "catalog sets" in play(save, "false-worth", "grant-item", "Longsword|1|500 gp", fail=True)
        assert "No list price" in play(save, "unknown", "trade-buy", "Carved Whistle", fail=True)
        assert "for 300 cp" in play(save, "whistle", "trade-buy", "Carved Whistle|1|2 gp 2 ep")
        assert "for 150 cp" in play(save, "whistle-sale", "trade-sell", "Carved Whistle|1|99 gp")
        assert "positive price" in play(save, "fraction", "trade-buy", "Unknown token|1|1,5 gp", fail=True)
        for i, gem in enumerate(("Ruby", "Rubino", "Rubis", "Rubí", "Rubin")):
            play(save, f"gift-{i}", "grant-item", f"{gem}|1|1,000 gp|gem")
            assert "for 100000 cp" in play(save, f"sell-gem-{i}", "trade-sell", f"{gem}|1|5 gp")
        play(save, "false-sign", "grant-item", "Ruby (1000 gp)|1||gem")
        assert "for 500 cp" in play(save, "sell-false-sign", "trade-sell", "Ruby (1000 gp)|1|5 gp")
        play(save, "catalog-alias", "grant-item", "Spada lunga +1|1|||Longsword +1")
        assert "for 25000 cp" in play(save, "alias-sale", "trade-sell", "Spada lunga +1")
        play(save, "magic", "trade-buy", "Cloak of Protection|1|5 gp")
        assert "for 25000 cp" in play(save, "magic-sale", "trade-sell", "Cloak of Protection|1|5000 gp")
        play(save, "potion", "grant-item", "Potion of Climbing")
        assert "for 2500 cp" in play(save, "potion-sale", "trade-sell", "Potion of Climbing|1|900 gp")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper FROM play_state").fetchone() == (504100,)
        assert db.execute("SELECT name,quantity FROM inventory ORDER BY name").fetchall() == [
            ("Arrows", 20), ("Quarterstaff", 1), ("Shortbow", 1),
        ]
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []
    backup, = save.parent.glob(save.name + ".v11-backup.*")
    with sqlite3.connect(backup) as db:
        assert db.execute("SELECT copper FROM play_state").fetchone() == (2000,)


def sold_weapon(save):
    start(save)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "sell-staff", "trade-sell", "Quarterstaff")
        play(save, "sell-bow", "trade-sell", "Shortbow")
    play(save, "granary", "move", "Willowbank Granary")
    play(save, "fight", "fight", "--dice", "18", "2")
    assert "need a ready bow" in play(save, "no-bow", "shoot", fail=True)
    assert "Unarmed attack 17 hits for 3 damage" in play(save, "hit", "attack", "--dice", "13")


def spoken_coins(save):
    start(save)
    assert "Specify gain or spend" in play(save, "unsigned", "coins", "3 gp", fail=True)
    assert "receive 1157 cp" in play(save, "gain", "coins", "+1 pp 1 gp 1 ep 7 cp")
    assert "1 pp, 1 gp, 5 sp, 9 cp" in run("look", save)
    assert "spend 50 cp" in play(save, "silver", "coins", "−5 sp")
    assert "purse was 891 cp short" in play(save, "spend", "coins", "-20 gp")
    assert "(replayed)" in play(save, "spend", "coins", "-20 gp")
    assert "0 gp, 0 sp, 0 cp" in run("look", save)
    assert "receive 120000 cp" in play(save, "dotted", "coins", "+1.200 gp")
    assert "receive 120000 cp" in play(save, "spaced", "coins", "+1\u202f200 gp")
    assert "Specify gain or spend" in play(save, "mixed", "coins", "+1.200,000 gp", fail=True)


def haggles(save):
    start(save)
    play(save, "road", "move", "South Road")
    play(save, "gate", "move", "Treedale South Gate")
    play(save, "market", "move", "Gate Market")
    play(save, "money", "coins", "+1 gp")
    assert "90% of list" in play(save, "discount", "haggle", "nell", "--dice", "12")
    assert "(replayed)" in play(save, "discount", "haggle", "nell", "--dice", "12")
    assert "already haggled" in play(save, "repeat", "haggle", "nell deception", fail=True)
    assert "125% of list" in play(save, "raised", "haggle", "orren intimidation", "--dice", "7")
    prices = run("shops", save)
    assert "blanket), 18 cp" in prices and "torch), 3 cp" in prices
    assert "for 18 cp" in play(save, "blanket", "buy", "nell blanket")
    assert "for 3 cp" in play(save, "torch", "buy", "orren torch")
    assert "for 10 cp" in play(save, "sell-blanket", "sell", "nell blanket")


def compare_reference(save):
    result = subprocess.run(
        ["node", Path(__file__).with_name("economy-reference.mjs")],
        capture_output=True, text=True, timeout=60,
    )
    assert result.returncode == 0, (result.stdout, result.stderr)
    marker = "ECONOMY_TRACE "
    trace, = [json.loads(line[len(marker):]) for line in result.stdout.splitlines() if line.startswith(marker)]
    start(save)
    with sqlite3.connect(save) as db:
        db.executescript("DELETE FROM inventory; UPDATE play_state SET copper=2000")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        for index, outcome in enumerate(trace):
            item = outcome["item"]
            amount = item.get("price", item.get("worth"))
            price = f"{amount} gp" if amount is not None else ""
            fields = [item["item"], str(item["qty"]), price, *item.get("tags", [])]
            action = f"trade-{item['action']}" if "action" in item else "grant-item"
            play(save, f"compare-{index}", action, "|".join(fields), fail=not outcome["accepted"])
            with sqlite3.connect(save) as db:
                purse, = db.execute("SELECT copper FROM play_state").fetchone()
                gear = db.execute("SELECT name,quantity,worth FROM inventory").fetchall()
            assert purse == outcome["purse"], (item, purse, outcome)
            assert sorted(gear) == sorted(map(tuple, outcome["equipment"])), (item, gear, outcome)
    print(f"{len(trace)} OGM-to-C transactions matched on acceptance, purse and inventory.")


if __name__ == "__main__":
    prices()
    with tempfile.TemporaryDirectory(prefix="treedale-economy-") as directory:
        folder = Path(directory)
        trade(folder / "trade.sqlite")
        sold_weapon(folder / "unarmed.sqlite")
        spoken_coins(folder / "coins.sqlite")
        haggles(folder / "haggle.sqlite")
        if "--reference" in sys.argv[2:]:
            compare_reference(folder / "reference.sqlite")
    print("Catalog prices, coin values, inventory trades, haggling and migration passed.")
