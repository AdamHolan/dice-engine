"""Exercise the city market, timed work, and durable stock through the CLI."""

import concurrent.futures
from pathlib import Path
import sqlite3
import tempfile

from smoke import run
from willowbank import play, remove_market_schema, start


def reach_gate(save):
    start(save)
    play(save, "road", "move", "South Road")
    play(save, "gate", "move", "Treedale South Gate")


def work_and_trade(save):
    reach_gate(save)
    assert "Gate Market" in run("look", save)
    assert "no market stalls" in run("shops", save)
    play(save, "market", "move", "Gate Market")
    play(save, "closing", "wait-until", "18:00")
    assert "Nell Briar (nell), open" not in run("shops", save)
    assert "stall is closed" in play(save, "before-dawn", "buy", "nell ration", fail=True)
    assert "gate-manifest" not in run("jobs", save)
    assert "unavailable" in play(save, "too-early", "take-job", "gate-manifest", fail=True)
    play(save, "dawn", "wait-until", "06:00")
    shops = run("shops", save)
    assert "Nell Briar (nell), open" in shops and "Orren Pike (orren), open" in shops
    assert "Trail ration (ration), 5 cp, 4 in stock" in shops
    assert "need 5 cp" in play(save, "too-poor", "buy", "nell ration", fail=True)
    assert "only 3" in play(save, "too-many", "buy", "orren torch 4", fail=True)
    assert "Use buy" in play(save, "zero", "buy", "orren torch 0", fail=True)
    assert "Use buy" in play(save, "bad", "buy", "orren torch 2extra", fail=True)
    assert "Carry the grain manifest (gate-manifest) [open]" in run("jobs", save)
    play(save, "book", "take-job", "gate-manifest")
    assert "unavailable" in play(save, "wrong-place", "deliver", "gate-manifest", fail=True)
    play(save, "yard", "move", "Carters' Yard")
    assert "receive 18 cp" in play(save, "pay", "deliver", "gate-manifest")
    assert "(replayed)" in play(save, "pay", "deliver", "gate-manifest")
    play(save, "back", "move", "Gate Market")
    assert "used 0 of the 1" in play(save, "bad-dice", "buy", "nell blanket", "--dice", "6", fail=True)
    assert "blanket), 20 cp, 1 in stock" in run("shops", save)
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        results = list(pool.map(lambda _: play(save, "last-blanket", "buy", "nell blanket"), range(2)))
    assert sum("(replayed)" in result for result in results) == 1
    assert "only 0" in play(save, "sold-out", "buy", "nell blanket", fail=True)
    assert "1 x Wool blanket" in run("inventory", save)
    run("npc-purse", save, "nell", "0")
    assert "cannot cover" in play(save, "no-change", "sell", "nell blanket", fail=True)
    assert "1 x Wool blanket" in run("inventory", save)
    assert "blanket), 20 cp, 0 in stock" in run("shops", save)
    run("npc-purse", save, "nell", "60")
    assert "do not have" in play(save, "oversell", "sell", "nell blanket 2", fail=True)
    assert "for 10 cp" in play(save, "return-blanket", "sell", "nell blanket")
    assert "(replayed)" in play(save, "return-blanket", "sell", "nell blanket")
    assert "blanket), 20 cp, 1 in stock" in run("shops", save)
    assert "Wool blanket" not in run("inventory", save)
    play(save, "batch", "buy", "nell ration 2")
    assert "2 x Trail ration" in run("inventory", save)
    assert "ration), 5 cp, 2 in stock" in run("shops", save)
    play(save, "night", "wait-until", "18:00")
    assert "stall is closed" in play(save, "after-hours", "buy", "orren torch", fail=True)
    play(save, "morning", "wait-until", "06:00")
    assert "ration), 5 cp, 2 in stock" in run("shops", save)
    run("npc-schedule", save, "nell", "Carters' Yard", "0")
    assert "Nell Briar (nell), closed" in run("shops", save)
    assert "stall is closed" in play(save, "travelling-stall", "sell", "nell ration", fail=True)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper FROM play_state").fetchone() == (0,)
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='nell'").fetchone() == (60,)
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='gate-factor'").fetchone() == (18,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def market_migration(save):
    reach_gate(save)
    play(save, "morning", "wait-until", "07:10")
    with sqlite3.connect(save) as db:
        remove_market_schema(db)
        db.execute("PRAGMA user_version=10")
    assert "Gate Market" in run("look", save)
    play(save, "market", "move", "Gate Market")
    assert "gate-manifest) [rival-delivered]" in run("jobs", save)
    play(save, "to-yard", "move", "Carters' Yard")
    assert "Tern Ash (yard-porter)" in run("look", save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='yard-porter'").fetchone() == (18,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-market-") as directory:
        folder = Path(directory)
        work_and_trade(folder / "trade.sqlite")
        market_migration(folder / "migrated.sqlite")
    print("Festival market trade, limited stock, city work and migration passed.")
