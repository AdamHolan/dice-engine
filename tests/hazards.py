"""Check independent spell and inventory hazards through the native CLI."""

from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import actor_view
from healing import spell_result
from potions import grant
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def add_mage(save, x):
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", x, 4)


def grease_alongside_moonbeam(save):
    start_caster(save, 5)
    add_mage(save, 9)
    place(save, 10, 3, "wall")
    place(save, 10, 6, "wall")
    spell_result(save, "beam", "cast", "moonbeam 10,7")
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE encounter_hazard; PRAGMA user_version=38;")
    spell_result(save, "hold", "enemy-turn", "")
    result = spell_result(save, "grease", "cast", "grease 10,4")
    created, = result["details"]["hazard_events"]
    assert created["type"] == "created" and created["spell"] == "grease"
    placed, = [event for event in result["details"]["rule_events"] if event["type"] == "area-placed"]
    assert placed["rule"] == "grease"
    view = look(save)
    assert view["concentration"] == "Moonbeam"
    assert view["hazard_cells"] == view["difficult_cells"] == [[10, 4], [11, 4], [10, 5], [11, 5]]
    assert view["cloud_cells"] == [] and actor_view(save, "mage")["visible_to_player"]

    spell_result(save, "hold-again", "enemy-turn", "")
    spell_result(save, "approach", "step", "8,4")
    result = spell_result(save, "push", "shove", "mage", 20, 1, 1)
    slipped, = result["details"]["hazard_events"]
    assert slipped["trigger"] == "entry" and slipped["fell"] and actor_view(save, "mage")["prone"]
    assert result["details"]["forced_moves"][0]["to"] == [10, 4]
    spell_result(save, "drop", "end-concentration", "")
    assert look(save)["concentration"] is None and look(save)["hazard_cells"] == view["hazard_cells"]

    spell_result(save, "pass", "end-turn", "")
    result = spell_result(save, "stand-and-hold", "enemy-turn", "", 20)
    check, = result["details"]["hazard_events"]
    assert result["details"]["stand"]["actor"] == "mage"
    assert check["trigger"] == "turn-end" and not check["fell"]
    result = spell_result(save, "another-patch", "cast", "grease 10,4", 1)
    created, slipped = result["details"]["hazard_events"]
    assert created["type"] == "created" and slipped["trigger"] == "cast" and slipped["fell"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_hazard").fetchone() == (2,)
        first, second = [row[0] for row in db.execute("SELECT expires FROM encounter_hazard ORDER BY expires")]
        assert second > first
        db.execute("UPDATE play_state SET seconds=?", (first - 6,))
    position(save, "mage", 13, 4)
    expired, = spell_result(save, "first-expires", "enemy-turn", "")["details"]["hazard_events"]
    assert expired["type"] == "expired" and look(save)["hazard_cells"] == view["hazard_cells"]
    spell_result(save, "wait", "end-turn", "")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET seconds=?", (second - 6,))
    expired, = spell_result(save, "second-expires", "enemy-turn", "")["details"]["hazard_events"]
    assert expired["type"] == "expired" and look(save)["hazard_cells"] == []


def ball_bearings_careful_and_normal(save):
    start_caster(save, 5)
    grant(save, "bags", "Ball Bearings (bag of 1000)|2")
    add_mage(save, 12)
    assert "within 5 feet" in play(save, "too-far", "spread-bearings", "6,4", fail=True)
    result = spell_result(save, "spread", "spread-bearings", "4,4")
    created, = result["details"]["hazard_events"]
    assert created["type"] == "created" and created["item"] == "ball-bearings"
    assert spell_result(save, "spread", "spread-bearings", "4,4")["replayed"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT quantity FROM inventory WHERE name LIKE 'Ball Bearings%'").fetchone() == (1,)
        assert db.execute("SELECT expires FROM encounter_hazard").fetchone() == (0,)
    assert look(save)["difficult_cells"] == []
    spell_result(save, "hold", "enemy-turn", "")
    result = spell_result(save, "careful", "step-careful", "4,4")
    crossed, = result["details"]["hazard_events"]
    assert crossed["type"] == "crossed-carefully" and result["rolls"] == []
    assert actor_view(save, "worker")["movement_feet"] == 20
    spell_result(save, "leave", "step", "3,4")
    result = spell_result(save, "normal", "step", "4,4", 1)
    slipped, = result["details"]["hazard_events"]
    assert slipped["trigger"] == "entry" and slipped["dc"] == 10 and slipped["fell"]
    assert actor_view(save, "worker")["prone"]
    spell_result(save, "spread-again", "spread-bearings", "5,5")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_hazard").fetchone() == (2,)
        assert db.execute("SELECT sum(quantity) FROM inventory WHERE name LIKE 'Ball Bearings%'").fetchone() == (None,)


def enemy_grease_and_careful_entry(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "2", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 12, 4)
    spell_result(save, "fog", "enemy-cast", "fog-cloud 8,4")
    spell_result(save, "pass", "end-turn", "")
    result = spell_result(save, "grease", "enemy-cast", "grease 4,4")
    created, = result["details"]["hazard_events"]
    assert created["caster"] == "mage" and created["spell"] == "grease"
    assert [4, 4] in look(save)["cloud_cells"] and [4, 4] in look(save)["hazard_cells"]
    result = spell_result(save, "slow", "step-careful", "4,4", 1)
    check, = result["details"]["hazard_events"]
    assert check["trigger"] == "entry" and check["fell"]
    assert actor_view(save, "worker")["movement_feet"] == 10


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-hazards-") as directory:
        root = Path(directory)
        grease_alongside_moonbeam(root / "grease.sqlite")
        ball_bearings_careful_and_normal(root / "bearings.sqlite")
        enemy_grease_and_careful_entry(root / "careful.sqlite")
    print("Independent Grease and ball-bearing hazards, timed expiry, forced entry, and careful movement passed.")
