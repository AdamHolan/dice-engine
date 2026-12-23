"""Exercise the consumable and spell paths against the same healing state."""

import os
from pathlib import Path
import sqlite3
import tempfile
from unittest.mock import patch

from conditions import actor_view
from healing import spell_result
from smoke import PACK, run
from spell_slots import look, start_caster
from willowbank import play


def grant(save, turn, item):
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        return play(save, turn, "grant-item", item)


def potions(save):
    start_caster(save, 5)
    tiers = (
        ("Potion of Healing", 2, 2),
        ("Potion of Greater Healing", 4, 4),
        ("Potion of Superior Healing", 8, 8),
        ("Potion of Supreme Healing", 10, 20),
    )
    for index, (name, count, bonus) in enumerate(tiers):
        with sqlite3.connect(save) as db:
            db.execute("UPDATE play_state SET hp=1,max_hp=120 WHERE id=1")
        grant(save, f"grant-{index}", name)
        rolls = tuple(1 + i % 4 for i in range(count))
        turn_id = f"drink-{index}"
        result = spell_result(save, turn_id, "drink", name, *rolls)
        heal = result["details"]["healing"]
        healing_event, = [event for event in result["details"]["rule_events"] if event["type"] == "healing"]
        assert healing_event["rule"] == name.lower().replace(" ", "-")
        assert heal["item"] == name and heal["remaining"] == 0
        assert heal["rolled_amount"] == heal["restored"] == sum(rolls) + bonus
        assert result["rolls"] == [{"sides": 4, "face": face} for face in rolls]
        assert look(save)["hp"] == 1 + sum(rolls) + bonus
        assert name not in run("inventory", save)
        replay = spell_result(save, turn_id, "drink", name, *rolls)
        assert replay["replayed"] and replay["details"] == result["details"]


def aliases_and_safety(save):
    start_caster(save, 5)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=8 WHERE id=1")
    grant(save, "grant-alias", "Red Draught|1|||Potion of Healing")
    result = spell_result(save, "alias", "drink", "red draught", 4, 4)
    heal = result["details"]["healing"]
    assert heal["item"] == "Potion of Healing" and heal["rolled_amount"] == 10 and heal["restored"] == 2
    assert "Red Draught" not in run("inventory", save)
    play(save, "mystery", "grant-unidentified", "Clouded Vial")
    assert "Identify" in play(save, "unsafe", "drink", "Clouded Vial", fail=True)
    assert "Clouded Vial" in run("inventory", save)
    assert "not a supported healing potion" in play(save, "staff", "drink", "Quarterstaff", fail=True)
    assert "Quarterstaff" in run("inventory", save)
    assert "do not carry" in play(save, "missing", "drink", "", fail=True)


def combat_potions(save):
    start_caster(save, 5)
    grant(save, "grant", "Potion of Healing|2")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    play(save, "disengage", "disengage")
    play(save, "step", "step", "1,4")
    play(save, "end", "end-turn")
    spell_result(save, "chill", "enemy-cast", "chill-touch", 18, 1, 1, 1, 1)
    assert look(save)["hp"] == 6 and actor_view(save, "worker")["healing_blocked"]

    assert "Missing a manual d4" in play(save, "partial", "drink", "", "--dice", "4", fail=True)
    assert "2 x Potion of Healing" in run("inventory", save)
    assert not actor_view(save, "worker")["action_spent"]

    original = spell_result(save, "blocked", "drink", "", 2, 3)
    hurt = original["details"]
    assert hurt["healing"]["status"] == "blocked" and hurt["healing"]["restored"] == 0
    assert hurt["healing"]["rolled_amount"] == 7 and hurt["healing"]["remaining"] == 1
    assert hurt["hp_delta"] == 0 and hurt["spell_slot_deltas"] == [0] * 9
    assert actor_view(save, "worker")["action_spent"]
    assert "already spent your action" in play(save, "twice", "drink", "", fail=True)
    assert "1 x Potion of Healing" in run("inventory", save)
    replay = spell_result(save, "blocked", "drink", "", 2, 3)
    assert replay["replayed"] and replay["details"] == original["details"]

    play(save, "after-drinking", "step", "2,4")
    play(save, "turn-over", "end-turn")
    assert not actor_view(save, "worker")["healing_blocked"]
    play(save, "wizard-holds", "enemy-turn")
    result = spell_result(save, "recovered", "drink", "", 2, 3)
    heal = result["details"]["healing"]
    assert heal["status"] == "resolved" and heal["restored"] == 4 and heal["remaining"] == 0
    assert look(save)["hp"] == 10 and "Potion of Healing" not in run("inventory", save)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-potions-") as directory:
        root = Path(directory)
        potions(root / "tiers.sqlite")
        aliases_and_safety(root / "aliases.sqlite")
        combat_potions(root / "combat.sqlite")
    print("Potion tiers, inventory use, replay, action costs, and Chill Touch passed.")
