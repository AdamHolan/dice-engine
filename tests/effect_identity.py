"""Check persistent player cast origins across CLI reopens and replacement."""

import os
from pathlib import Path
import sqlite3
import sys
import tempfile
from unittest.mock import patch

import smoke
from clouds import position
from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster


def durable(save):
    with sqlite3.connect(save) as db:
        return (
            db.execute("SELECT * FROM play_state").fetchall(),
            db.execute("SELECT * FROM encounter").fetchall(),
            db.execute("SELECT * FROM encounter_fighter ORDER BY seat").fetchall(),
            db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
            db.execute("SELECT * FROM moonbeam").fetchall(),
            db.execute("SELECT * FROM encounter_cloud ORDER BY source").fetchall(),
            db.execute("SELECT * FROM game_event ORDER BY sequence").fetchall(),
        )


def active_area(save, spell):
    with sqlite3.connect(save) as db:
        db.row_factory = sqlite3.Row
        until = db.execute("SELECT concentration_until FROM play_state").fetchone()[0]
        if spell == "moonbeam":
            row, = db.execute("SELECT * FROM moonbeam")
            assert row["owner"] == 1 and row["level"] == 2
            assert (row["save_success_numerator"], row["save_success_denominator"],
                    row["roll_pool_guard"]) == (1, 2, 0)
            return dict(row), until
        row, = db.execute("SELECT * FROM encounter_cloud")
        assert (row["encounter_id"], row["source"], row["kind"], row["rule_snapshot_version"]) == (1, 0, 24, 3)
        profile = dict(row)
        assert profile.pop("expires") == until
        return profile, until


def without_origins(events):
    return [{k: v for k, v in event.items() if k != "origin_cast_id"} for event in events]


def failed_replacement(save, spell, aim, faces):
    with sqlite3.connect(save) as db:
        db.execute("CREATE TRIGGER reject_cast BEFORE INSERT ON game_event WHEN NEW.id='late' "
                   "BEGIN SELECT RAISE(ABORT,'late cast failure'); END")
        # Skip the journal insert without raising. The deferred reference must fail at commit.
        db.execute("CREATE TRIGGER skip_cast BEFORE INSERT ON game_event WHEN NEW.id='missing' "
                   "BEGIN SELECT RAISE(IGNORE); END")
    before = durable(save)
    run("play-json", save, "invalid", "worker", "cast", spell + " 99,99", fail=True)
    assert durable(save) == before
    for command, message in (("late", "late cast failure"), ("missing", "FOREIGN KEY constraint failed")):
        error = run("play-json", save, command, "worker", "cast", aim, "--dice", *map(str, faces), fail=True)
        assert message in error, error
        assert durable(save) == before


def recast(save, spell):
    beam = spell == "moonbeam"
    start_caster(save, 11)
    add_mage(save, 8 if beam else 9)
    if beam:
        level, aim, faces = 2, "moonbeam 7,4", (20, 6, 7)
        exposure = ("step", "6,5", 20, 1, 1, 20)
    else:
        level, aim, faces = 5, "insect-plague 11,4", (20, 1, 2, 3, 4)
        exposure = ("enemy-turn", "", *faces)
    request = ("cast", aim, *faces)
    slots = look(save)["spell_slots"]
    casts, triggers, areas = [], [], []
    for name in ("first", "second"):
        if name == "second":
            failed_replacement(save, spell, aim, faces)
        cast = spell_result(save, name, *request)
        assert not cast["replayed"] and cast["id"] == name
        assert cast["details"]["spell_slot_deltas"][level - 1] == -1
        assert [r["sides"] for r in cast["rolls"]] == [20] + [10] * (len(faces) - 1)
        hit = cast["details"]["rule_events"][-1]
        assert hit["target"] == {"kind": "npc", "id": "mage"}
        assert (hit["rolled_damage"], hit["amount"]) == ((13, 6) if beam else (10, 5))
        slots[level - 1] -= 1
        assert look(save)["spell_slots"] == slots
        areas.append(active_area(save, spell))
        casts.append(cast)
        if beam:
            assert spell_result(save, name + "-turn", "enemy-turn", "")["rolls"] == []
        trigger = spell_result(save, name + "-trigger", *exposure)
        assert not trigger["replayed"] and trigger["details"]["spell_slot_deltas"] == [0] * 9
        damage = trigger["details"]["rule_events"][-1]
        assert damage["type"] == "damage" and damage["rule"] == spell
        assert damage["source"] == {"kind": "player", "id": "worker"}
        assert damage["target"]["id"] == ("worker" if beam else "mage")
        assert damage["amount"] == (1 if beam else 5)
        for result in (cast, trigger):
            assert all(e["origin_cast_id"] == name for e in result["details"]["rule_events"])
        if not beam:
            hazards = cast["details"]["hazard_events"]
            assert [e["origin_cast_id"] for e in hazards] == (
                ["first", "first"] if name == "first" else ["first", "second", "second"])
            assert trigger["details"]["hazard_events"][0]["origin_cast_id"] == name
        triggers.append(trigger)
        if beam and name == "first":
            assert spell_result(save, "leave", "step", "5,6")["rolls"] == []

    # The owner/seat and trigger profile stay the same, only origin and expiry change.
    assert active_area(save, spell) == areas[1]
    (first_profile, first_until), (second_profile, second_until) = areas
    assert first_profile.pop("origin_cast_id") == "first"
    assert second_profile.pop("origin_cast_id") == "second"
    assert first_until < second_until and first_profile == second_profile
    for first, second in (casts, triggers):
        assert first["id"] != second["id"] and first["rolls"] == second["rolls"]
        assert without_origins(first["details"]["rule_events"]) == without_origins(second["details"]["rule_events"])
    if not beam:
        assert [e["type"] for e in casts[1]["details"]["hazard_events"]] == [
            "concentration-ended", "created", "damage"]
        assert without_origins(triggers[0]["details"]["hazard_events"]) == without_origins(
            triggers[1]["details"]["hazard_events"])
        assert triggers[1]["details"]["hazard_events"][0]["trigger"] == "turn-end"

    with sqlite3.connect(save) as db:
        for trigger in triggers:
            origin = trigger["details"]["rule_events"][-1]["origin_cast_id"]
            paid = db.execute("SELECT actor_id, action, target, json_extract(details, ?) "
                              "FROM game_event WHERE id=?", (f"$.spell_slot_deltas[{level - 1}]", origin))
            assert paid.fetchall() == [("worker", "cast", aim, -1)]
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []
    before = durable(save)
    for original, command in ((casts[0], request), (triggers[0], exposure)):
        replay = spell_result(save, original["id"], *command)
        assert replay == {**original, "replayed": True}
        assert durable(save) == before
    changed = run("play-json", save, "first", "worker", "cast", aim, "--dice",
                  *map(str, faces[:-1]), "1", fail=True)
    assert "already belongs to a different action" in changed
    assert durable(save) == before
    return before


def migration(save, spell, legacy):
    """Use a real v81 binary when provided, otherwise recreate its active table shapes."""
    beam = spell == "moonbeam"
    request = ("cast", "moonbeam 7,4", 20, 6, 7) if beam else ("cast", "insect-plague 11,4", 20, 1, 2, 3, 4)
    with patch.object(smoke, "BIN", legacy or smoke.BIN):
        start_caster(save, 11)
        add_mage(save, 8 if beam else 9)
        original = spell_result(save, "old", *request)
    with sqlite3.connect(save) as db:
        if not legacy:
            db.executescript("ALTER TABLE moonbeam DROP COLUMN origin_cast_id;"
                             "ALTER TABLE encounter_cloud DROP COLUMN origin_cast_id;"
                             "PRAGMA user_version=81;")
            db.execute("UPDATE game_event SET details=replace(details, ?, '') WHERE id='old'",
                       (',"origin_cast_id":"old"',))
            for key in ("rule_events", "hazard_events"):
                if key in original["details"]:
                    original["details"][key] = without_origins(original["details"][key])
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        history = db.execute("SELECT * FROM game_event ORDER BY sequence").fetchall()
        assert "origin_cast_id" not in db.execute("SELECT details FROM game_event WHERE id='old'").fetchone()[0]
    assert spell_result(save, "old", *request) == {**original, "replayed": True}
    assert active_area(save, spell)[0]["origin_cast_id"] is None
    if beam:
        spell_result(save, "hold", "enemy-turn", "")
        hit = spell_result(save, "entry", "step", "6,5", 20, 1, 1, 20)
        spell_result(save, "exit", "step", "5,6")
    else:
        hit = spell_result(save, "end", "enemy-turn", "", 20, 1, 2, 3, 4)
    assert hit["details"]["rule_events"][-1]["amount"] == (1 if beam else 5)
    assert "origin_cast_id" not in str(hit["details"])
    assert active_area(save, spell)[0]["origin_cast_id"] is None
    new = spell_result(save, "known", *request)
    assert new["details"]["rule_events"][-1]["origin_cast_id"] == "known"
    if not beam:
        ended, created, damage = new["details"]["hazard_events"]
        assert "origin_cast_id" not in ended
        assert created["origin_cast_id"] == damage["origin_cast_id"] == "known"
    assert active_area(save, spell)[0]["origin_cast_id"] == "known"
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT * FROM game_event ORDER BY sequence").fetchmany(len(history)) == history
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []
        for table in ("moonbeam", "encounter_cloud"):
            assert any(row[2:5] == ("game_event", "origin_cast_id", "id")
                       for row in db.execute(f"PRAGMA foreign_key_list({table})"))


def interrupted(save, spell):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    slot, faces = (1, ()) if spell == "moonbeam" else (4, (20,))
    result = spell_result(save, "stopped", "cast", spell + " 7,4", *faces)
    assert result["details"]["countered"] and result["details"]["spell_slot_deltas"][slot] == -1
    assert "origin_cast_id" not in str(result["details"])
    with sqlite3.connect(save) as db:
        assert not db.execute("SELECT * FROM moonbeam").fetchall()
        assert not db.execute("SELECT * FROM encounter_cloud").fetchall()


def npc_control(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 9, 4)
    result = spell_result(save, "npc", "enemy-cast", "insect-plague 14,4")
    assert result["details"]["hazard_events"][0]["caster"] == "mage"
    assert "origin_cast_id" not in str(result["details"])
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT source,origin_cast_id FROM encounter_cloud").fetchall() == [(1, None)]


def long_cast_id(save):
    # Six recipients fit the original rule event budget even at maximum command ID length.
    start_caster(save, 11)
    targets = [f"m{i}" for i in range(6)]
    for name in targets:
        run("npc-add", save, name, name, "Willowbank", "guard")
    spell_result(save, "fight", "fight", ",".join(targets), 19, 2, 3, 4, 5, 6, 7)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=8+seat,y=4 WHERE seat>0")
    origin = "x" * 63
    result = spell_result(save, origin, "cast", "insect-plague 11,4", *([20, 1, 1, 1, 1] * 6))
    events = result["details"]["rule_events"]
    assert len(events) == 19 and all(e["origin_cast_id"] == origin for e in events)
    assert active_area(save, "insect-plague")[0]["origin_cast_id"] == origin


def explicit_turns(save, spell):
    # In resource turns the mage's turn starts in a separate end-turn command.
    beam = spell == "moonbeam"
    start_caster(save, 11)
    add_mage(save, 8 if beam else 9)
    request = ("moonbeam 7,4",) if beam else ("insect-plague 11,4", 20, 1, 2, 3, 4)
    cast = spell_result(save, "origin", "cast", *request)
    end = spell_result(save, "finish", "end-turn", "", *((20, 6, 7) if beam else ()))
    hold = spell_result(save, "hold", "enemy-turn", "", *(() if beam else (20, 1, 2, 3, 4)))
    return cast, end, hold


def check_explicit_turns(folder, spell, legacy):
    with patch.dict(os.environ):
        os.environ.pop("TREEDALE_TURN_MODE", None)
        results = explicit_turns(folder / f"{spell}-explicit.sqlite", spell)
        cast, end, hold = results
        hit = end if spell == "moonbeam" else hold
        assert hit["details"]["rule_events"][-1]["origin_cast_id"] == cast["id"] != hit["id"]
        assert hit["details"]["spell_slot_deltas"] == [0] * 9
        if legacy:
            with patch.object(smoke, "BIN", legacy):
                baseline = explicit_turns(folder / f"{spell}-explicit-v81.sqlite", spell)
            for result in results:
                for key in ("rule_events", "hazard_events"):
                    if key in result["details"]:
                        result["details"][key] = without_origins(result["details"][key])
            assert results == baseline


def check_recasts(folder, legacy=None):
    for spell in ("moonbeam", "insect-plague"):
        first = recast(folder / f"{spell}-recast.sqlite", spell)
        assert recast(folder / f"{spell}-repeat.sqlite", spell) == first
        migration(folder / f"{spell}-migration.sqlite", spell, legacy)
        interrupted(folder / f"{spell}-interrupted.sqlite", spell)
        check_explicit_turns(folder, spell, legacy)
    npc_control(folder / "npc-origin.sqlite")
    long_cast_id(folder / "long-origin.sqlite")
    print("Moonbeam and Insect Plague recasts, trigger ownership and historical replay passed.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-identity-") as directory:
        check_recasts(Path(directory), Path(sys.argv[2]).resolve() if len(sys.argv) == 3 else None)
