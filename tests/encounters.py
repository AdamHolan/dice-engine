"""Exercise unplanned fights and spells through independent native commands."""

from pathlib import Path
import sqlite3
import tempfile

from smoke import BUNDLE, PACK, run
from willowbank import play


def create(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", "1", "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")


def pursuit(save):
    create(save)
    run("npc-add", save, "wizard", "Visiting Wizard", "South Road", "archmage", "16", "0", "1")
    assert "HP 16/99  AC 15  First-level slots 0  Third-level slots 1" in run("npc", save, "wizard")
    assert "absent" in play(save, "remote", "fight", "wizard", fail=True)
    play(save, "road", "move", "South Road")
    assert "Visiting Wizard (wizard)" in run("look", save)
    assert "You act first" in play(save, "challenge", "fight", "wizard", "--dice", "17", "3")
    assert "used 0 of the 3" in play(save, "bad-spell", "cast", "magic-missile", "--dice", "4", "4", "4", fail=True)
    assert "Third-level slots 1  Reaction ready" in run("npc", save, "wizard")
    assert "First-level slots: 2" in run("look", save)
    assert "uses Counterspell" in play(save, "spell-one", "cast", "magic-missile")
    assert "(replayed)" in play(save, "spell-one", "cast", "magic-missile")
    assert "Third-level slots 0  Reaction unavailable" in run("npc", save, "wizard")
    assert "First-level slots: 1" in run("look", save)
    assert "no first-level spell slots" in play(save, "spent", "enemy-cast", "magic-missile", fail=True)
    assert "Reaction unavailable" in run("npc", save, "wizard")
    assert "no direct route" in play(save, "wrong-exit", "enemy-escape", "Orchard Ditch", fail=True)
    assert "escapes to Willowbank" in play(save, "escape", "enemy-escape", "Willowbank")
    assert "Visiting Wizard (wizard) in Willowbank\nHP 16/99  AC 15  First-level slots 0  Third-level slots 0" in (
        run("npc", save, "wizard")
    )
    assert "absent" in play(save, "empty-road", "fight", "wizard", fail=True)
    play(save, "pursue", "move", "Willowbank")
    play(save, "challenge-again", "fight", "wizard", "--dice", "17", "3")
    assert "15 force damage" in play(save, "spell-two", "cast", "magic-missile", "--dice", "4", "4", "4")
    assert "HP 1/99" in run("npc", save, "wizard")
    play(save, "wizard-misses", "enemy-melee", "--dice", "2")
    assert "The NPC dies" in play(save, "strike", "attack", "--dice", "12", "1")
    assert "HP 0/99" in run("npc", save, "wizard")
    assert "(wizard) [dead]" in run("look", save)
    assert "absent or dead" in play(save, "body", "fight", "wizard", fail=True)
    assert run("journal", save).count("uses Counterspell") == 1
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter").fetchone() == (0,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def concentration(save):
    create(save)
    run("npc-add", save, "wizard", "Visiting Wizard", "Willowbank", "archmage", "99", "1", "0")
    play(save, "challenge", "fight", "wizard", "--dice", "17", "3")
    assert "AC is now 14" in play(save, "ward", "cast", "shield-of-faith")
    assert "Concentrating" in run("look", save)
    assert "bonus action" in play(save, "second-ward", "cast", "shield-of-faith", fail=True)
    assert "bonus-action spell" in play(save, "same-turn", "cast", "magic-missile", fail=True)
    assert "misses" in play(save, "staff-miss", "attack", "--dice", "3")
    assert "Missing a manual d20" in play(save, "incomplete", "enemy-cast", "magic-missile",
                                         "--dice", "1", "1", "1", fail=True)
    assert "First-level slots 1" in run("npc", save, "wizard")
    assert "HP 10/10  AC 14" in run("look", save)
    assert "Concentration breaks" in play(save, "returns-fire", "enemy-cast", "magic-missile",
                                          "--dice", "1", "1", "1", "3")
    assert "HP 4/10  AC 12" in run("look", save)
    assert "Concentrating" not in run("look", save)
    assert "First-level slots 0" in run("npc", save, "wizard")


def guard_and_timed_effect(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank Cookhouse", "guard")
    play(save, "ward", "cast", "shield-of-faith")
    for i in range(5):
        play(save, f"cookhouse-{i}", "move", "Willowbank Cookhouse")
        play(save, f"back-{i}", "move", "Willowbank")
    assert "AC 12" in run("look", save) and "Concentrating" not in run("look", save)
    play(save, "cookhouse", "move", "Willowbank Cookhouse")
    run("npc-add", save, "ally", "Companion", "Willowbank Cookhouse", "guard")
    run("npc-side", save, "ally", "party")
    play(save, "join", "recruit", "ally")
    assert "Watch Officer" in play(save, "fight-guard", "fight", "watch", "--dice", "5", "15")
    assert "unavailable" in play(save, "no-magic", "enemy-cast", "magic-missile", fail=True)
    assert "misses" in play(save, "guard-miss", "enemy-turn", "--dice", "1")
    assert "withdraw to Willowbank" in play(save, "retreat", "withdraw", "Willowbank")
    assert "Travel order: stay" in run("npc", save, "ally")
    play(save, "reunite", "move", "Willowbank Cookhouse")
    play(save, "follow", "follow", "ally")
    assert "Watch Officer (watch) in Willowbank Cookhouse" in run("npc", save, "watch")


def main():
    assert "Native spell execution: first-level casting, one target" in run("spell", PACK, "magic-missile")
    assert "Native spell execution: archmage reaction" in run("spell", PACK, "counterspell")
    with tempfile.TemporaryDirectory(prefix="treedale-encounters-") as directory:
        folder = Path(directory)
        pursuit(folder / "pursuit.sqlite")
        concentration(folder / "concentration.sqlite")
        guard_and_timed_effect(folder / "guard.sqlite")
    print("Unplanned encounters, spell reactions, concentration and pursuit passed.")


if __name__ == "__main__":
    main()
