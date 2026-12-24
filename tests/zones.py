"""Exercises spell areas against a saved campaign with fixed combat dice."""

from pathlib import Path
import json
import sqlite3
import tempfile

from effect_identity import check_recasts
from healing import spell_result
from smoke import BUNDLE, PACK, run
from willowbank import play, remove_zones_schema


def create(save, level="3"):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", level, "14", "14", "18", "16", "16", "10")
    play(save, "arrive", "start", "caster")
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")


def persistent_damage(save):
    create(save)
    play(save, "ward", "cast", "shield-of-faith")
    play(save, "fight", "fight", "watch", "--dice", "18", "2")
    with sqlite3.connect(save) as db:
        remove_zones_schema(db)
        db.execute("PRAGMA user_version=8")
    assert "AC 14" in run("look", save) and "Second-level slots: 2" in run("look", save)
    run("npc-defense", save, "watch", "radiant", "resistance")
    assert "Missing a manual d10" in play(save, "bad-cast", "cast", "moonbeam 5,4", "--dice", "3", fail=True)
    assert "AC 14" in run("look", save)
    cast = play(save, "cast", "cast", "moonbeam 5,4", "--dice", "20", "3", "4")
    assert "Moonbeam deals 1 radiant damage to Watch Officer" in cast, cast
    assert "(replayed)" in play(save, "cast", "cast", "moonbeam 5,4", "--dice", "20", "3", "4")
    assert "HP 10/11" in run("npc", save, "watch")
    scene = run("look", save)
    assert "AC 12" in scene and "Concentrating on Moonbeam." in scene and "* Moonbeam" in scene
    play(save, "guard", "enemy-melee", "--dice", "1")
    assert "You move Moonbeam to 7,4." in play(save, "relocate", "move-beam", "7,4")
    assert "HP 10/11" in run("npc", save, "watch")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT x,y,origin_cast_id FROM moonbeam").fetchone() == (7, 4, "cast")
        assert db.execute("SELECT concentration_until FROM play_state").fetchone() == (63660,)
    play(save, "guard-again", "enemy-melee", "--dice", "1")
    play(save, "disengage", "disengage")
    entered = play(save, "enter", "step", "6,5", "--dice", "20", "3", "3", "20")
    assert "Moonbeam deals 3 radiant damage to Reed" in entered and "Concentration holds" in entered
    play(save, "outside", "step", "5,6")
    assert "Moonbeam deals" not in play(save, "reenter", "step", "6,5")
    play(save, "end", "end-turn")
    starts_in_beam = spell_result(save, "turn-start", "enemy-turn", "", 20, 1, 1, 1)
    assert "Moonbeam deals 1 radiant damage to Reed" in starts_in_beam["message"]
    assert "Concentration breaks" in starts_in_beam["message"] and "* Moonbeam" not in run("look", save)
    assert starts_in_beam["details"]["rule_events"][-1]["origin_cast_id"] == "cast"
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM moonbeam").fetchone() == (0,)
    backup, = save.parent.glob(save.name + ".v8-backup.*")
    with sqlite3.connect(backup.as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (8,)


def upcast_and_expiration(save):
    create(save, "5")
    play(save, "fight", "fight", "watch", "--dice", "18", "2")
    cast = play(save, "burst", "cast", "moonbeam@3 5,4", "--dice", "1", "4", "4", "4")
    assert "12 radiant damage" in cast and "The NPC dies." in cast
    view = run("look", save)
    assert "Combat with" not in view and "Concentrating on Moonbeam" in view
    assert "Second-level slots: 3" in view and "Third-level slots: 1" in view
    play(save, "expire", "wait", "1")
    assert "Concentrating on Moonbeam" not in run("look", save)


def active_profile_migration(save):
    create(save, "5")
    play(save, "fight", "fight", "watch", "--dice", "18", "2")
    play(save, "beam", "cast", "moonbeam 5,4", "--dice", "20", "3", "4")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT save_success_numerator,save_success_denominator,roll_pool_guard FROM moonbeam").fetchone() == (1, 2, 0)
        # Recreate the actual pre-profile schema while retaining an active area.
        db.executescript("ALTER TABLE moonbeam DROP COLUMN save_success_numerator;"
                         "ALTER TABLE moonbeam DROP COLUMN save_success_denominator;"
                         "ALTER TABLE moonbeam DROP COLUMN roll_pool_guard;"
                         "ALTER TABLE moonbeam DROP COLUMN origin_cast_id;"
                         "PRAGMA user_version=54;")
    assert "Concentrating on Moonbeam" in run("look", save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("SELECT x,y,level,save_success_numerator,save_success_denominator,roll_pool_guard FROM moonbeam").fetchone() == (5, 4, 2, 1, 2, 0)
        assert db.execute("SELECT origin_cast_id FROM moonbeam").fetchone() == (None,)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        receipts = db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall()
    assert "(replayed)" in play(save, "beam", "cast", "moonbeam 5,4", "--dice", "20", "3", "4")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall() == receipts
        before = db.execute("SELECT x,y,level,save_success_numerator,save_success_denominator FROM moonbeam").fetchone()
    play(save, "beam", "cast", "moonbeam 6,4", "--dice", "20", "3", "4", fail=True)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT x,y,level,save_success_numerator,save_success_denominator FROM moonbeam").fetchone() == before
        assert db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall() == receipts


def failed_followup_preserves_committed_area(save):
    create(save, "5")
    play(save, "fight", "fight", "watch", "--dice", "18", "2")
    cast = play(save, "beam", "cast", "moonbeam 5,4", "--dice", "20", "3", "4")
    assert "Moonbeam" in cast
    play(save, "watch-turn", "enemy-melee", "--dice", "1")
    with sqlite3.connect(save) as db:
        committed = (
            db.execute("SELECT slots_two,concentration_kind FROM play_state WHERE id=1").fetchone(),
            db.execute("SELECT x,y,level,save_success_numerator,save_success_denominator FROM moonbeam").fetchall(),
            db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
            db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall(),
        )
    error = play(save, "failed-area-followup", "move-beam", "99,99", fail=True)
    assert "board" in error or "square" in error, error
    with sqlite3.connect(save) as db:
        after_failure = (
            db.execute("SELECT slots_two,concentration_kind FROM play_state WHERE id=1").fetchone(),
            db.execute("SELECT x,y,level,save_success_numerator,save_success_denominator FROM moonbeam").fetchall(),
            db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
            db.execute("SELECT id,action,dice FROM game_event ORDER BY sequence").fetchall(),
        )
    assert after_failure == committed
    assert committed[0][0] == 2 and committed[1] == [(5, 4, 2, 1, 2)]
    assert "Concentrating on Moonbeam." in run("look", save)


def deterministic_entry(first, second):
    def prepare(save):
        create(save, "5")
        play(save, "fight", "fight", "watch", "--dice", "18", "2")
        play(save, "beam", "cast", "moonbeam 5,4", "--dice", "20", "3", "4")
        play(save, "guard", "enemy-melee", "--dice", "1")
        play(save, "relocate", "move-beam", "7,4")
        play(save, "guard-again", "enemy-melee", "--dice", "1")
        play(save, "disengage", "disengage")

    def durable(save):
        with sqlite3.connect(save) as db:
            return (
                db.execute("SELECT hp,slots_one,slots_two,slots_three,concentration_kind FROM play_state WHERE id=1").fetchone(),
                db.execute("SELECT turn,round,action_spent,zone_used FROM encounter WHERE id=1").fetchone(),
                db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                db.execute("SELECT x,y,level,save_success_numerator,save_success_denominator FROM moonbeam").fetchall(),
                db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
            )

    prepare(first)
    prepare(second)
    receipts = []
    for save in (first, second):
        result = json.loads(run("play-json", save, "entry", "worker", "step", "6,5",
                                "--dice", "20", "3", "3", "20"))
        assert result.get("rolls"), result
        assert result["details"]["rule_events"][-1]["origin_cast_id"] == "beam"
        receipts.append(result)
    assert receipts[0] == receipts[1]
    assert receipts[0]["rolls"] == [
        {"sides": 20, "face": 20}, {"sides": 10, "face": 3},
        {"sides": 10, "face": 3}, {"sides": 20, "face": 20},
    ], receipts[0]["rolls"]
    assert durable(first) == durable(second)


def main():
    assert "persistent concentration area" in run("spell", PACK, "moonbeam")
    with tempfile.TemporaryDirectory(prefix="treedale-zones-") as directory:
        folder = Path(directory)
        persistent_damage(folder / "persistent.sqlite")
        upcast_and_expiration(folder / "upcast.sqlite")
        active_profile_migration(folder / "active-profile-migration.sqlite")
        failed_followup_preserves_committed_area(folder / "failed-followup.sqlite")
        deterministic_entry(folder / "entry-repeat-a.sqlite", folder / "entry-repeat-b.sqlite")
        check_recasts(folder)
    print("Saved Moonbeam areas, relocation, damage triggers, concentration and expiration passed.")


if __name__ == "__main__":
    main()
