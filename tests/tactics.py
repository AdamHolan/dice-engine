"""Run multi-actor battles across real save and process boundaries."""

from pathlib import Path
import sqlite3
import subprocess
import tempfile

from encounters import create
from smoke import BIN, run
from willowbank import play, remove_simulation_schema


def group_fight(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard", "6", "0", "0")
    run("npc-add", save, "sage", "Visiting Wizard", "Willowbank", "archmage", "16", "1", "1")
    run("npc-add", save, "tracker", "Tracker", "Willowbank", "guard")
    run("npc-goal", save, "tracker", "hunt")
    assert "Goal: hunt" in run("npc", save, "tracker")
    assert "only once" in play(save, "duplicate", "fight", "sage,sage", fail=True)
    assert "3 opponents" in play(save, "fight", "fight", "watch,sage,tracker", "--dice", "18", "10", "14", "6")
    view = run("look", save)
    assert "Round 1" in view
    assert view.index("Reed (worker) at") < view.index("Visiting Wizard (sage) at") < view.index("Watch Officer (watch) at") < view.index("Tracker (tracker) at")
    assert "Name the opponent" in play(save, "ambiguous", "attack", fail=True)
    assert "beyond melee reach" in play(save, "range", "attack", "sage", fail=True)
    assert "occupied" in play(save, "blocked", "step", "4,4", fail=True)
    assert "beyond" in play(save, "distance", "step", "14,4", fail=True)
    assert "25 feet left" in play(save, "approach", "step", "4,3")
    assert "4,3, initiative 20, 25 ft left" in run("look", save)
    strike = play(save, "attack-watch", "attack", "watch", "--dice", "20", "4", "4")
    assert "critically hits for 10 damage" in strike and "The NPC dies" in strike
    assert "Combat with Visiting Wizard" in run("look", save)
    assert "escapes to South Road" in play(save, "wizard-flees", "enemy-turn")
    assert "First-level slots 1" in run("npc", save, "sage")
    assert "Combat with Tracker" in run("look", save)
    assert "Tracker 5 misses" in play(save, "tracker-approaches", "enemy-turn", "--dice", "2")
    view = run("look", save)
    assert "your turn" in view and "Round 2" in view and "4,3, initiative 20, 30 ft left" in view
    assert "Tracker (tracker) at 4,4" in view
    assert "Watch Officer (watch) [dead]" in view
    assert "wrong-turn" not in run("journal", save)
    assert "withdraw to Willowbank Granary" in play(save, "retreat", "withdraw", "Willowbank Granary")
    assert "Visiting Wizard (sage) in South Road" in run("npc", save, "sage")
    assert "Combat with" not in run("look", save)


def reactions_and_resources(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    run("npc-add", save, "sage", "Visiting Wizard", "Willowbank", "archmage", "99", "1", "1")
    play(save, "fight", "fight", "watch,sage", "--dice", "18", "3", "12")
    assert "Visiting Wizard uses Counterspell" in play(save, "covered", "cast", "magic-missile watch")
    assert "HP 11/11" in run("npc", save, "watch")
    assert "Third-level slots 0  Reaction unavailable" in run("npc", save, "sage")
    reply = play(save, "wizard-casts", "enemy-turn", "--dice", "1", "1", "1")
    assert "casts Magic Missile for 6 force damage" in reply
    assert "(replayed)" in play(save, "wizard-casts", "enemy-turn", "--dice", "1", "1", "1")
    assert "First-level slots 0" in run("npc", save, "sage")
    assert "HP 4/10" in run("look", save)
    play(save, "watch-miss", "enemy-turn", "--dice", "2")
    assert "hits Watch Officer for 6 force damage" in play(save, "uncovered", "cast", "magic-missile watch",
                                                          "--dice", "1", "1", "1")
    assert "misses" in play(save, "wizard-no-slots", "enemy-turn", "--dice", "1")
    assert "HP 5/11" in run("npc", save, "watch")
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def movement_and_terminal_autoplay(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "17", "3")
    assert "0 feet left" in play(save, "run", "step", "9,4", "--dice", "1")
    assert "remaining movement" in play(save, "extra", "step", "10,4", fail=True)
    result = subprocess.run([BIN, "session", save, "worker"], input="end-turn\nlook\nquit\n",
                            text=True, capture_output=True, timeout=15, check=True)
    assert not result.stderr, result.stderr
    assert "Watch Officer holds position" in result.stdout
    assert "Round 2" in result.stdout and "9,4, initiative 19, 30 ft left" in result.stdout
    assert "move toward the exit" in play(save, "withdraw-far", "withdraw", "Willowbank Granary")
    assert "Combat with" in run("look", save)
    play(save, "watch", "enemy-turn", "--dice", "1")
    assert "withdraw to Willowbank Granary" in play(save, "withdraw-again", "withdraw", "Willowbank Granary")
    assert "Combat with" not in run("look", save)


def migrate_version_three(save):
    create(save)
    run("npc-add", save, "sage", "Visiting Wizard", "Willowbank", "archmage", "16", "0", "1")
    play(save, "engage", "fight", "sage", "--dice", "18", "2")
    play(save, "countered", "cast", "magic-missile")
    with sqlite3.connect(save) as db:
        remove_simulation_schema(db)
        db.executescript("DROP TABLE battlefield_terrain; DROP TABLE encounter_fighter; DROP TABLE encounter;"
                         " CREATE TABLE encounter(id, npc_id, turn, npc_reaction, player_bonus);"
                         " INSERT INTO encounter VALUES(1,'sage',2,0,1);"
                         " ALTER TABLE npc_combatant DROP COLUMN goal;"
                         " ALTER TABLE npc_combatant DROP COLUMN defenses;"
                         " ALTER TABLE play_state DROP COLUMN death_successes;"
                         " ALTER TABLE play_state DROP COLUMN slots_three;"
                         " ALTER TABLE play_state DROP COLUMN death_failures; PRAGMA user_version=3;")
    view = run("look", save)
    assert "opponent's turn" in view and "initiative 20" in view and "initiative 4" in view
    assert "HP 16/99  AC 15  First-level slots 0  Third-level slots 0  Reaction unavailable" in run("npc", save, "sage")
    play(save, "sage-leaves", "enemy-turn")
    assert "in Willowbank Granary" in run("npc", save, "sage")
    backup, = save.parent.glob(save.name + ".v3-backup.*")
    with sqlite3.connect(backup.as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (3,)


def a_blocked_exit_changes_the_plan(save):
    create(save)
    run("npc-add", save, "sage", "Visiting Wizard", "Willowbank", "archmage", "16", "0", "0")
    play(save, "engage", "fight", "sage", "--dice", "18", "2")
    play(save, "disengage", "disengage")
    play(save, "block-west", "step", "1,4")
    play(save, "wait", "end-turn")
    assert "escapes to South Road" in play(save, "flee", "enemy-turn")
    assert "in South Road" in run("npc", save, "sage")


def main():
    with tempfile.TemporaryDirectory(prefix="treedale-tactics-") as directory:
        folder = Path(directory)
        group_fight(folder / "group.sqlite")
        reactions_and_resources(folder / "reactions.sqlite")
        movement_and_terminal_autoplay(folder / "movement.sqlite")
        migrate_version_three(folder / "migrate.sqlite")
        a_blocked_exit_changes_the_plan(folder / "blocked-exit.sqlite")
    print("Multi-actor initiative, tactical movement, autonomous NPCs and save migration passed.")


if __name__ == "__main__":
    main()
