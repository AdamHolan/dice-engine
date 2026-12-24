"""Check damage and restraint across area entry, turn boundaries, and saves."""

from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster


def tentacles_shove_and_escape(save):
    start_caster(save, 7)
    add_mage(save, 6)
    created, = spell_result(save, "tentacles", "cast", "black-tentacles 7,4")["details"]["hazard_events"]
    assert created["type"] == "created" and [7, 4] in look(save)["difficult_cells"]
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "5,4")
    result = spell_result(save, "shove", "shove", "mage", 20, 1, 1, 1, 2, 3)
    caught, = result["details"]["hazard_events"]
    assert caught["trigger"] == "entry" and caught["save"] == "dex" and caught["restrained"]
    assert caught["damage_type"] == "bludgeoning" and caught["damage"] == 6
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "damage-pool-rolled", "damage", "restraint-resolved",
    ]
    assert result["details"]["rule_events"][-1]["active"]
    assert actor_view(save, "mage")["movement_feet"] == 0
    result = spell_result(save, "end-turn", "end-turn", "", 2, 3, 4)
    crushed, = result["details"]["hazard_events"]
    assert crushed["trigger"] == "turn-start" and crushed["damage"] == 9
    assert all(roll["sides"] == 6 for roll in result["rolls"])
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "damage-pool-rolled", "damage", "restraint-resolved",
    ]
    assert not any(event["type"] == "saving-throw" for event in result["details"]["rule_events"])
    result = spell_result(save, "break-free", "enemy-break-free", "worker dex", 20)
    freed, = result["details"]["hazard_events"]
    assert freed["check"] == "dex" and freed["escaped"] and actor_view(save, "mage")["action_spent"]
    run("npc-goal", save, "mage", "hunt")
    spell_result(save, "move", "enemy-turn", "")
    result = spell_result(save, "next-turn", "end-turn", "")
    assert result["rolls"] == [] and "hazard_events" not in result["details"]
    assert actor_view(save, "mage")["x"] == 6 and not actor_view(save, "mage")["restrained"]
    spell_result(save, "mage-attacks", "enemy-turn", "", 1)
    result = spell_result(save, "second-shove", "shove", "mage", 20, 1, 20)
    escaped, = result["details"]["hazard_events"]
    assert escaped["saved"] and escaped["damage"] == 0 and len(result["rolls"]) == 3
    assert all(roll["sides"] != 6 for roll in result["rolls"])
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "damage", "restraint-resolved",
    ]
    assert not any(event["type"] == "damage-pool-rolled" for event in result["details"]["rule_events"])
    assert result["details"]["rule_events"][-1]["applied"] is False


def caster_loses_own_tentacles(save):
    start_caster(save, 7)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 10, 4)
    cast = spell_result(save, "tentacles", "enemy-cast", "black-tentacles 9,4", 1, 1, 1, 1, 20)
    created, caught = cast["details"]["hazard_events"]
    assert created["type"] == "created" and caught["trigger"] == "cast"
    assert caught["target"] == "mage" and caught["damage"] == 3 and caught["restrained"]
    assert [event["type"] for event in cast["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "damage-pool-rolled", "damage", "restraint-resolved",
    ]
    result = spell_result(save, "start-mage-turn", "end-turn", "", 1, 1, 1, 1)
    ended, caught = result["details"]["hazard_events"]
    assert ended["type"] == "condition-concentration-ended"
    assert ended["released_holds"] == [{"target": "mage", "still_restrained": False}]
    assert "released_holds" not in caught
    assert caught["type"] == "damage" and caught["trigger"] == "turn-start" and caught["damage"] == 3
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "damage-pool-rolled", "damage", "restraint-resolved",
    ]
    assert not any(event["type"] == "saving-throw" for event in result["details"]["rule_events"])
    assert look(save)["difficult_cells"] == [] and not actor_view(save, "mage")["restrained"]


def wind_push_at_turn_start(save):
    start_caster(save, 7)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "guard", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,guard", 19, 11, 1)
    position(save, "mage", 14, 8)
    position(save, "guard", 7, 4)
    spell_result(save, "gust", "cast", "gust-of-wind 15,4")
    result = spell_result(save, "tentacles", "enemy-cast", "black-tentacles 8,4", 1, 1, 1, 1, 1)
    created, caught = result["details"]["hazard_events"]
    assert created["type"] == "created" and caught["trigger"] == "entry" and caught["damage"] == 3
    assert result["details"]["forced_moves"][0]["to"] == [10, 4]
    assert actor_view(save, "guard")["restrained"]


def insect_plague_cast_entry_and_end(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    run("npc-add", save, "ward", "Ward", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "ward", "hold")
    spell_result(save, "fight", "fight", "mage,ward", 19, 11, 1)
    position(save, "mage", 9, 4)
    position(save, "ward", 10, 4)
    run("npc-defense", save, "mage", "piercing", "resistance")
    result = spell_result(save, "plague", "cast", "insect-plague@6 11,4",
                          1, 1, 2, 3, 4, 5, 20, 6, 7, 8, 9, 10)
    with sqlite3.connect(save) as db:
        snapshot = db.execute(
            "SELECT rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,"
            "rule_save_denominator,rule_step_count,rule_step_0_op,rule_step_1_op,rule_step_2_op,"
            "rule_step_3_op,rule_pool_base_level,rule_pool_count,rule_pool_sides,rule_pool_bonus,"
            "rule_pool_per_slot FROM encounter_cloud WHERE kind=24"
        ).fetchone()
    assert snapshot == (3, 0, 2, 1, 2, 4, 12, 13, 3, 14, 5, 4, 10, 0, 1), snapshot
    created, mage_hit, ward_hit = result["details"]["hazard_events"]
    assert created["spell"] == "insect-plague" and result["details"]["spell_slot_deltas"][5] == -1
    assert [(hit["target"], hit["saved"], hit["rolled_damage"], hit["damage"])
            for hit in (mage_hit, ward_hit)] == [
        ("mage", False, 15, 7), ("ward", True, 40, 20),
    ]
    rule_events = result["details"]["rule_events"]
    assert [event["type"] for event in rule_events] == [
        "area-targets-selected", "saving-throw", "damage-pool-rolled", "damage",
        "saving-throw", "damage-pool-rolled", "damage",
    ]
    assert [event.get("target", {}).get("id") for event in rule_events[1:]] == [
        "mage", "mage", "mage", "ward", "ward", "ward",
    ]
    assert [9, 4] in look(save)["lightly_obscured_cells"] and actor_view(save, "mage")["visible_to_player"]
    position(save, "ward", 14, 8)
    result = spell_result(save, "hold", "enemy-turn", "", 1, *([1] * 5))
    hit, = result["details"]["hazard_events"]
    assert hit["trigger"] == "turn-end" and not hit["saved"] and hit["damage"] == 2
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "damage-pool-rolled", "damage",
    ]
    assert [event.get("target", {}).get("id") for event in result["details"]["rule_events"]] == [
        None, "mage", "mage", "mage",
    ]
    # The ward is still inside the area. Pin this save and the upcast pool too.
    result = spell_result(save, "ward-holds", "enemy-turn", "", 20, *([3] * 5))
    hit, = result["details"]["hazard_events"]
    assert hit["target"] == "ward" and hit["trigger"] == "turn-end"
    assert hit["saved"] and hit["rolled_damage"] == 15 and hit["damage"] == 7
    result = spell_result(save, "enter", "step", "7,4", 1, *([1] * 5), 20)
    hit, = result["details"]["hazard_events"]
    assert hit["trigger"] == "entry" and hit["damage"] == 5 and hit["target"] == "worker"
    assert hit["origin_cast_id"] == "plague"
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "damage-pool-rolled", "damage",
    ]
    assert [event.get("target", {}).get("id") for event in result["details"]["rule_events"]] == [
        None, "worker", "worker", "worker",
    ]
    assert actor_view(save, "worker")["movement_feet"] == 5
    spell_result(save, "leave", "step", "6,4")
    result = spell_result(save, "pass", "end-turn", "")
    assert result["rolls"] == [] and "hazard_events" not in result["details"]


def upgrade_preserves_restraint(save):
    start_caster(save, 5)
    add_mage(save, 9)
    spell_result(save, "web", "cast", "web 8,4", 1)
    with sqlite3.connect(save) as db:
        db.execute("PRAGMA user_version=41")
    assert actor_view(save, "mage")["restrained"] and look(save)["concentration"] == "Web"
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def active_area_schema_migration(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage", 19, 11)
    position(save, "mage", 9, 4)
    cast = spell_result(save, "plague", "cast", "insect-plague 11,4", 1, 1, 2, 3, 4)
    assert cast["details"]["hazard_events"][0]["spell"] == "insect-plague"
    with sqlite3.connect(save) as db:
        active = db.execute("SELECT source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side "
                            "FROM encounter_cloud WHERE kind=24").fetchone()
        assert active and active[2:5] == (11, 4, 5)
        db.executescript("CREATE TABLE encounter_cloud_v55 ("
                         "encounter_id INTEGER NOT NULL,source INTEGER NOT NULL,"
                         "kind INTEGER NOT NULL CHECK(kind BETWEEN 11 AND 15 OR kind IN (18,20,21) OR kind BETWEEN 23 AND 27),"
                         "x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15),y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
                         "level INTEGER NOT NULL CHECK(level BETWEEN 1 AND 9),expires INTEGER NOT NULL,dc INTEGER NOT NULL,"
                         "entries INTEGER NOT NULL CHECK(entries BETWEEN 0 AND 255),"
                         "held INTEGER NOT NULL CHECK(held BETWEEN 0 AND 255),"
                         "burned INTEGER NOT NULL CHECK(burned BETWEEN 0 AND 65535),"
                         "end_x INTEGER NOT NULL CHECK(end_x BETWEEN 0 AND 15),"
                         "end_y INTEGER NOT NULL CHECK(end_y BETWEEN 0 AND 9),"
                         "hot_side INTEGER NOT NULL CHECK(hot_side BETWEEN -1 AND 1),"
                         "PRIMARY KEY(encounter_id,source),"
                         "FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE);"
                         "INSERT INTO encounter_cloud_v55 SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side FROM encounter_cloud;"
                         "DROP TABLE encounter_cloud;ALTER TABLE encounter_cloud_v55 RENAME TO encounter_cloud;"
                         "PRAGMA user_version=55;")
    view = look(save)
    assert view["concentration"] == "Insect Plague"
    with sqlite3.connect(save) as db:
        migrated = db.execute("SELECT source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side,"
                              "rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,"
                              "rule_save_denominator,rule_step_count FROM encounter_cloud WHERE kind=24").fetchone()
        assert migrated[:13] == active and migrated[13:] == (0, 0, 0, 0, 1, 0)
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        receipts = db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall()
    replay = spell_result(save, "plague", "cast", "insect-plague 11,4", 1, 1, 2, 3, 4)
    assert replay["replayed"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall() == receipts
    trigger = spell_result(save, "after-migration", "enemy-turn", "", *([1] * 5))
    assert "origin_cast_id" not in trigger["details"]["hazard_events"][0]
    assert trigger["details"]["hazard_events"]
    with sqlite3.connect(save) as db:
        snapshot = db.execute("SELECT rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,"
                              "rule_save_denominator,rule_step_count,rule_pool_base_level,rule_pool_count,"
                              "rule_pool_sides,rule_pool_bonus,rule_pool_per_slot FROM encounter_cloud WHERE kind=24").fetchone()
        assert snapshot == (3, 0, 2, 1, 2, 4, 5, 4, 10, 0, 1)


def active_pool_snapshot_migration(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage", 19, 11)
    position(save, "mage", 9, 4)
    spell_result(save, "plague", "cast", "insect-plague 11,4", 1, 1, 2, 3, 4)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT rule_snapshot_version FROM encounter_cloud WHERE kind=24").fetchone() == (3,)
        db.execute("UPDATE encounter_cloud SET rule_snapshot_version=1 WHERE kind=24")
        for column in ("rule_pool_base_level", "rule_pool_count", "rule_pool_sides", "rule_pool_bonus", "rule_pool_per_slot"):
            db.execute(f"ALTER TABLE encounter_cloud DROP COLUMN {column}")
        db.execute("PRAGMA user_version=56")
    assert look(save)["concentration"] == "Insect Plague"
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        snapshot = db.execute("SELECT rule_snapshot_version,rule_save_numerator,rule_save_denominator,"
                              "rule_pool_base_level,rule_pool_count,rule_pool_sides,rule_pool_per_slot "
                              "FROM encounter_cloud WHERE kind=24").fetchone()
        assert snapshot == (1, 1, 2, 0, 0, 0, 0)
        old_receipt_count = db.execute("SELECT count(*) FROM game_event").fetchone()[0]
    spell_result(save, "plague", "cast", "insect-plague 11,4", 1, 1, 2, 3, 4)
    assert spell_result(save, "after-migration", "enemy-turn", "", *([1] * 5))["details"]["hazard_events"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM game_event").fetchone()[0] == old_receipt_count + 1
        snapshot = db.execute("SELECT rule_snapshot_version,rule_pool_base_level,rule_pool_count,"
                              "rule_pool_sides,rule_pool_per_slot FROM encounter_cloud WHERE kind=24").fetchone()
        assert snapshot == (3, 5, 4, 10, 1)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)


def active_v57_snapshot_migration(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage", 19, 11)
    position(save, "mage", 9, 4)
    spell_result(save, "plague", "cast", "insect-plague 11,4", 1, 1, 2, 3, 4)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_cloud SET rule_snapshot_version=2 WHERE kind=24")
        for column in ("rule_second_pool_count", "rule_second_pool_sides", "rule_second_pool_bonus",
                       "rule_second_pool_per_slot", "rule_second_damage_type"):
            db.execute(f"ALTER TABLE encounter_cloud DROP COLUMN {column}")
        db.execute("PRAGMA user_version=57")
    assert look(save)["concentration"] == "Insect Plague"
    spell_result(save, "v57-first-trigger", "enemy-turn", "", *([1] * 5))
    with sqlite3.connect(save) as db:
        snapshot = db.execute("SELECT rule_snapshot_version,rule_pool_count,rule_pool_sides,"
                              "rule_second_pool_count FROM encounter_cloud WHERE kind=24").fetchone()
        assert snapshot == (3, 4, 10, 0)
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-damaging-areas-") as directory:
        root = Path(directory)
        tentacles_shove_and_escape(root / "escape.sqlite")
        caster_loses_own_tentacles(root / "concentration.sqlite")
        wind_push_at_turn_start(root / "wind.sqlite")
        insect_plague_cast_entry_and_end(root / "plague.sqlite")
        upgrade_preserves_restraint(root / "upgrade.sqlite")
        active_area_schema_migration(root / "active-area-migration.sqlite")
        active_pool_snapshot_migration(root / "active-pool-migration.sqlite")
        active_v57_snapshot_migration(root / "v57-active-pool-migration.sqlite")
    print("Black Tentacles, Insect Plague, recurring damage, forced entry, and save upgrades passed.")
