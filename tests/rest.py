"""Recovery spends finite resources and advances the shared campaign clock."""

from pathlib import Path
import tempfile

from smoke import run
from willowbank import play
from zones import create


def rest(save):
    create(save, "3")
    play(save, "fight", "fight", "watch", "--dice", "2", "18")
    assert "active combat" in play(save, "cannot-camp", "long-rest", fail=True)
    play(save, "wounded", "enemy-melee", "--dice", "18", "6")
    play(save, "fire-bolts", "cast", "magic-missile", "--dice", "1", "1", "1")
    play(save, "watch-miss", "enemy-melee", "--dice", "1")
    play(save, "escape", "withdraw", "Willowbank Granary")
    assert "HP 3/10" in run("look", save)
    run("npc-schedule", save, "watch", "South Road", "0")
    assert "Missing a manual d6" in play(save, "failed-rest", "short-rest", "2", "--dice", "1", fail=True)
    assert "Hit Dice: 3/3 d6" in run("look", save)
    assert "on the road from Willowbank" in run("npc", save, "watch")
    play(save, "patch-up", "short-rest", "3", "--dice", "1", "1", "1")
    view = run("look", save)
    assert "Day 1, 18:40:" in view and "HP 10/10" in view and "Hit Dice: 0/3 d6" in view
    assert "First-level slots: 3" in view, view
    assert "in South Road" in run("npc", save, "watch")
    assert "(replayed)" in play(save, "patch-up", "short-rest", "3", "--dice", "1", "1", "1")
    assert "You have 0 left" in play(save, "spent", "short-rest", "1", fail=True)
    play(save, "camp", "long-rest")
    view = run("look", save)
    assert "Day 2, 02:40:" in view and "Hit Dice: 1/3 d6" in view and "First-level slots: 4" in view
    assert "24-hour period" in play(save, "repeat-camp", "long-rest", fail=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-rest-") as directory:
        rest(Path(directory) / "rest.sqlite")
    print("Hit Dice, rest recovery, spell slots and elapsed world time passed.")
