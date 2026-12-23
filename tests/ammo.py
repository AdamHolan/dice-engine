"""Ammunition bundles, shortbow shots, and saved encounter tallies."""

import json
import os
from pathlib import Path
import sqlite3
import tempfile
from unittest.mock import patch

from encounters import create
from smoke import PACK, run
from willowbank import play, remove_ammo_schema, start


def ready_bow(save, guard="watch"):
    run("npc-add", save, guard, "Watch Officer", "Willowbank", "guard")
    play(save, f"fight-{guard}", "fight", guard, "--dice", "18", "2")
    play(save, f"disengage-{guard}", "disengage")
    play(save, f"move-{guard}", "step", "3,7")
    play(save, f"skip-{guard}", "end-turn")
    play(save, f"wait-{guard}", "enemy-turn")


def ordinary_shots(save):
    create(save)
    play(save, "small-quiver", "remove-item", "Arrows|18")
    ready_bow(save)
    assert "used 1 of the 2 supplied dice" in play(save, "rollback", "shoot", "watch", "--dice", "1", "2", fail=True)
    assert "2 x Arrows" in run("inventory", save)
    shot = ("shoot", "watch", "--dice", "1")
    result = play(save, "first-shot", *shot)
    assert "misses" in result and "1 left" in result
    assert "(replayed)" in play(save, "first-shot", *shot)
    assert "1 x Arrows" in run("inventory", save)
    play(save, "npc-again", "enemy-turn")
    assert "0 left" in play(save, "last-shot", "shoot", "watch", "--dice", "12", "1")
    play(save, "npc-last", "enemy-turn")
    assert "out of ordinary arrows" in play(save, "empty", "shoot", "watch", fail=True)
    assert "resolve the active combat" in play(save, "no-switch", "ammo-tracking", "off", fail=True).lower()
    assert "recover 1 arrow" in play(save, "win", "cast", "magic-missile watch", "--dice", "2", "2", "2")
    assert "(replayed)" in play(save, "win", "cast", "magic-missile watch", "--dice", "2", "2", "2")
    assert "1 x Arrows" in run("inventory", save)
    play(save, "variant", "ammo-tracking", "off")
    play(save, "remove-last", "remove-item", "Arrows")
    ready_bow(save, "other")
    assert "misses" in play(save, "untracked", "shoot", "other", "--dice", "1")
    assert "Arrows" not in run("inventory", save)


def magical_shots(save):
    create(save)
    play(save, "clear-plain", "remove-item", "Arrows|20")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "imbued", "grant-item", "+1 Arrows|2")
    ready_bow(save)
    run("npc-defense", save, "watch", "piercing", "resistance")
    assert "out of ordinary arrows" in play(save, "ordinary-empty", "shoot", "watch", fail=True)
    assert "do not carry identified arrows" in play(save, "wrong-kind", "shoot", "watch|Shortbow", fail=True)
    first = json.loads(run("play-json", save, "magic-one", "worker", "shoot", "watch|+1 Arrows",
                           "--dice", "11", "4"))
    assert "attack 16 hits for 3 damage" in first["message"]
    weapon = first["details"]["weapon_attack"]
    assert weapon["source"] == {"kind": "player", "id": "worker"}
    assert weapon["target"] == {"kind": "npc", "id": "watch"}
    assert weapon["weapon"] == "Shortbow" and weapon["ammo_kind"] == "arrows"
    assert weapon["damage_type"] == "piercing" and weapon["ammo_bonus"] == 1 and weapon["ammo_spent"]
    assert weapon["raw_damage"] == 7 and weapon["damage"] == 3
    assert "1 x +1 Arrows" in run("inventory", save)
    play(save, "npc-turn", "enemy-turn")
    second = play(save, "magic-two", "shoot", "watch|+1 Arrows", "--dice", "11", "4")
    assert "hits for 3 damage" in second and "0 left" in second, second
    inventory = run("inventory", save)
    assert "+1 Arrows" not in inventory


def fleeing(save):
    start(save)
    ready_bow(save)
    play(save, "shoot-one", "shoot", "watch", "--dice", "1")
    play(save, "wait-one", "enemy-turn")
    play(save, "shoot-two", "shoot", "watch", "--dice", "1")
    play(save, "wait-two", "enemy-turn")
    assert "withdraw to Willowbank Granary" in play(save, "flee", "withdraw", "Willowbank Granary")
    assert "18 x Arrows" in run("inventory", save)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_ammo").fetchone() == (0,)


def bundles_and_migration(save):
    start(save)
    play(save, "remove-starter", "remove-item", "Arrows|20")
    with sqlite3.connect(save) as db:
        remove_ammo_schema(db)
        db.execute("INSERT INTO inventory(name,quantity) VALUES('Arrows (20)',1),('Crossbow Bolts (20)',4)")
        db.execute("PRAGMA user_version=13")
    inv = run("inventory", save)
    assert "20 x Arrows" in inv and "4 x Crossbow Bolts" in inv
    assert "Arrows (20)" not in inv
    assert "receive" in play(save, "fund", "coins", "+8 gp")
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        assert "for 4 cp" in play(save, "bullets", "trade-buy", "Sling Bullets (20)")
        assert "20 x Sling Bullets" in run("inventory", save)
        assert "for 1 cp" in play(save, "few-bullets", "trade-sell", "Sling Bullets|7")
        assert "for 1 cp" in play(save, "more-bullets", "trade-sell", "Sling Bullets|13")
        assert "for 100 cp" in play(save, "needles", "trade-buy", "Blowgun Needles (50)")
        assert "50 x Blowgun Needles" in run("inventory", save)
        assert "for 5 cp" in play(save, "legacy-label", "trade-buy", "Arrows|1")
    play(save, "walk", "move", "South Road")
    play(save, "gate", "move", "Treedale South Gate")
    play(save, "market", "move", "Gate Market")
    assert "4 in stock (bundles of 20)" in run("shops", save)
    assert "for 400 cp" in play(save, "buy-out", "buy", "orren arrows 4")
    assert "101 x Arrows" in run("inventory", save)
    assert "only 0" in play(save, "empty-shop", "buy", "orren arrows", fail=True)
    assert "for 12 cp" in play(save, "sell-loose", "sell", "orren arrows 5")
    assert "0 in stock (bundles of 20), 5 loose" in run("shops", save)
    assert "96 x Arrows" in run("inventory", save)
    assert "for 37 cp" in play(save, "sell-refill", "sell", "orren arrows 15")
    assert "1 in stock (bundles of 20)" in run("shops", save)
    assert "for 100 cp" in play(save, "buy-refilled", "buy", "orren arrows")
    assert "101 x Arrows" in run("inventory", save)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-ammo-") as directory:
        folder = Path(directory)
        ordinary_shots(folder / "ordinary.sqlite")
        magical_shots(folder / "magic.sqlite")
        fleeing(folder / "flee.sqlite")
        bundles_and_migration(folder / "bundles.sqlite")
    print("Ammunition bundles, fractional prices, shot rollback, magic arrows and recovery passed.")
