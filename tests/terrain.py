"""Check terrain, visibility, cover and reactions across separate commands."""

from pathlib import Path
import sqlite3
import tempfile

from encounters import create
from smoke import run
from willowbank import play, remove_simulation_schema


def place(save, x, y, kind, fail=False):
    return run("terrain", save, "Willowbank", str(x), str(y), kind, fail=fail)


def guard(save):
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    play(save, "engage", "fight", "watch", "--dice", "18", "2")


def blocked_lines_and_cover(save):
    create(save)
    guard(save)
    assert "occupies" in place(save, 3, 4, "wall", fail=True)
    assert "an exit" in place(save, 1, 4, "cover", fail=True)
    play(save, "disengage", "disengage")
    play(save, "move-far", "step", "4,8")
    assert "used your action" in play(save, "no-second-action", "shoot", fail=True)
    play(save, "wait", "end-turn")
    play(save, "watch-holds", "enemy-turn")
    place(save, 4, 6, "cover")
    assert "4,8" in run("look", save)
    assert "o cover" in run("look", save)
    assert "Half cover gives +2 AC." in play(save, "blocked-shot", "shoot", "watch", "--dice", "13")
    assert "HP 11/11" in run("npc", save, "watch")
    play(save, "watch-holds-again", "enemy-turn")
    for x in range(1, 16):
        place(save, x, 6, "wall")
    assert "blocks line of sight" in play(save, "spell-wall", "cast", "magic-missile", fail=True)
    assert "blocks line of sight" in play(save, "arrow-wall", "shoot", fail=True)
    assert "First-level slots: 2" in run("look", save)
    play(save, "step-into-wall", "step", "4,6", fail=True)
    place(save, 4, 6, "clear")
    assert "9 force damage" in play(save, "spell-gap", "cast", "magic-missile", "--dice", "2", "2", "2")


def reactions_and_disengage(save):
    create(save)
    guard(save)
    hit = play(save, "run", "step", "1,4", "--dice", "15", "2")
    assert "opportunity attack hits (18) for 3 damage" in hit
    assert "HP 7/10" in run("look", save)
    assert "Reaction unavailable" in run("npc", save, "watch")
    assert "(replayed)" in play(save, "run", "step", "1,4", "--dice", "15", "2")
    assert "HP 7/10" in run("look", save)
    play(save, "back", "step", "3,4")
    assert "opportunity" not in play(save, "once", "step", "1,4")
    play(save, "end", "end-turn")
    play(save, "holds", "enemy-turn")
    assert "Reaction ready" in run("npc", save, "watch")
    play(save, "back-again", "step", "3,4")
    play(save, "disengage", "disengage")
    assert "opportunity" not in play(save, "safe", "step", "1,4")
    assert "Reaction ready" in run("npc", save, "watch")
    assert run("journal", save).count("opportunity attack hits") == 1


def reaction_used_to_attack_cannot_counter(save):
    create(save)
    run("npc-add", save, "mage", "Visiting Wizard", "Willowbank", "archmage", "99", "0", "1")
    play(save, "engage", "fight", "mage", "--dice", "18", "2")
    assert "opportunity attack misses" in play(save, "leave", "step", "1,4", "--dice", "1")
    assert "hits Visiting Wizard for 9" in play(save, "spell", "cast", "magic-missile", "--dice", "2", "2", "2")
    assert "Third-level slots 1  Reaction unavailable" in run("npc", save, "mage")


def fall_before_completing_movement(save):
    create(save)
    guard(save)
    action = play(save, "bad-run", "step", "1,4", "--dice", "20", "6", "6")
    assert "fall at 3,4 before reaching" in action and "13 damage" in action
    assert "HP 0/10" in run("look", save) and "Dying" in run("look", save)
    play(save, "watch-waits", "enemy-turn")
    assert "You regain 1 HP" in play(save, "get-up", "death-save", "--dice", "20")
    assert "at 3,4" in run("look", save)


def migrate_v4(save):
    create(save)
    guard(save)
    play(save, "step", "step", "3,5")
    with sqlite3.connect(save) as db:
        remove_simulation_schema(db)
        db.executescript("DROP TABLE battlefield_terrain; ALTER TABLE encounter_fighter DROP COLUMN disengaged;"
                         " ALTER TABLE npc_combatant DROP COLUMN defenses;"
                         " ALTER TABLE play_state DROP COLUMN death_successes;"
                         " ALTER TABLE play_state DROP COLUMN death_failures;"
                         " ALTER TABLE play_state DROP COLUMN slots_three;"
                         " DELETE FROM inventory WHERE name='Shortbow'; PRAGMA user_version=4;")
    assert "3,5, initiative 20, 25 ft left" in run("look", save)
    assert "Shortbow" in run("inventory", save)
    backup, = save.parent.glob(save.name + ".v4-backup.*")
    with sqlite3.connect(backup.as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (4,)


def main():
    with tempfile.TemporaryDirectory(prefix="treedale-terrain-") as directory:
        folder = Path(directory)
        blocked_lines_and_cover(folder / "cover.sqlite")
        reactions_and_disengage(folder / "reactions.sqlite")
        reaction_used_to_attack_cannot_counter(folder / "counter.sqlite")
        fall_before_completing_movement(folder / "fall.sqlite")
        migrate_v4(folder / "migrate.sqlite")
    print("Terrain, line of sight, cover, opportunity attacks and Disengage passed.")


if __name__ == "__main__":
    main()
