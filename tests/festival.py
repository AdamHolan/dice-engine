"""Follow Len's cart under different decisions and across a save upgrade."""

import concurrent.futures
from pathlib import Path
import sqlite3
import tempfile

from smoke import run
from willowbank import play, remove_festival_schema, start


def player_loads(save):
    start(save)
    play(save, "hire", "accept")
    play(save, "walk", "move", "Willowbank Granary")
    play(save, "tracks", "inspect")
    play(save, "seal", "secure")
    play(save, "back", "move", "Willowbank")
    play(save, "report", "report")
    assert "Load the festival cart (festival-cart) [open]" in run("jobs", save)
    assert "Len books you for 3 sp" in play(save, "book", "take-job", "festival-cart")
    assert "Loading begins at 05:30" in play(save, "early", "load-cart", fail=True)
    play(save, "sleep", "long-rest")
    assert "Day 2, 05:30" in play(save, "wake", "wait-until", "05:30")
    assert "24-hour clock" in play(save, "bad-time", "wait-until", "24:01", fail=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        results = list(pool.map(lambda _: play(save, "load", "load-cart"), range(2)))
    assert sum("(replayed)" in result for result in results) == 1
    assert all("pays you 3 sp" in result for result in results)
    assert "Day 2, 05:40:00" in run("look", save) and "0 gp, 9 sp, 2 cp" in run("look", save)
    assert "[paid]" in run("jobs", save)
    play(save, "dawn", "wait-until", "06:00")
    assert "wheel tracks" in run("look", save)
    play(save, "road", "move", "South Road")
    assert "wagon is stopped here" in run("look", save)
    assert "Len Alder (willowbank-festival-len)" in run("look", save)
    assert "Tess Rook" not in run("look", save)
    play(save, "late-road", "wait-until", "06:21")
    assert "wagon has gone ahead" in run("look", save)
    play(save, "gate", "move", "Treedale South Gate")
    assert "wagon stands in the festival delivery queue" in run("look", save)
    assert run("journal", save).count("Ten minutes later Len pays you 3 sp") == 1


def missed_shift(save):
    start(save)
    play(save, "book", "take-job", "festival-cart")
    play(save, "slow", "wait-until", "05:45")
    assert "shift is closed" in play(save, "late", "load-cart", fail=True)
    assert "claimed by Tess" in run("jobs", save)
    play(save, "later", "wait-until", "06:10")
    play(save, "road", "move", "South Road")
    assert "Tess Rook (willowbank-festival-tess)" in run("look", save)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper FROM play_state").fetchone() == (2,)
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='willowbank-festival-tess'").fetchone() == (30,)
    play(save, "past", "wait-until", "07:00")
    assert "Tess Rook (willowbank-festival-tess) in Treedale South Gate" in (
        run("npc", save, "willowbank-festival-tess")
    )


def migrate_after_dawn(save):
    start(save)
    play(save, "dawn", "wait-until", "06:10")
    with sqlite3.connect(save) as db:
        remove_festival_schema(db)
        db.execute("PRAGMA user_version=9")
    assert "claimed by Tess" in run("jobs", save)
    assert "Len Alder (willowbank-festival-len) in South Road" in run("npc", save, "willowbank-festival-len")
    play(save, "take-road", "move", "South Road")
    assert "Treedale South Gate" in run("look", save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='willowbank-festival-tess'").fetchone() == (30,)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-festival-") as directory:
        folder = Path(directory)
        player_loads(folder / "loaded.sqlite")
        missed_shift(folder / "missed.sqlite")
        migrate_after_dawn(folder / "migrated.sqlite")
    print("Festival cart booking, wages, replacement and route migration passed.")
