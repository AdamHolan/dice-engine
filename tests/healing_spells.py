"""Check ranged, bonus-action and multi-target healing through combat saves."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def ranged_recovery(save):
    start_caster(save, 9)
    run("npc-add", save, "attacker", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "medic", "Medic", "Willowbank", "archmage", "99", "1", "0")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=5")
    spell_result(save, "fight", "fight", "attacker,medic", 1, 18, 12)
    with sqlite3.connect(save) as db:
        db.executescript("UPDATE encounter_fighter SET bonus=0 WHERE npc_id IS NOT NULL; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; PRAGMA user_version=32;")
    spell_result(save, "down", "enemy-cast", "magic-missile", 1, 1, 1)
    assert look(save)["hp"] == 0 and actor_view(save, "medic")["current"]
    player, medic = (actor_view(save, actor) for actor in ("worker", "medic"))
    assert max(abs(player["x"] - medic["x"]), abs(player["y"] - medic["y"])) > 1
    revived = spell_result(save, "rescue", "enemy-cast", "healing-word player", 4)["details"]
    assert revived["healing"]["restored"] == 9 and revived["healing"]["target_kind"] == "player"
    assert look(save)["hp"] == 9 and actor_view(save, "medic")["current"]
    assert "already used your bonus action" in play(save, "repeat", "enemy-cast", "healing-word player", fail=True)
    assert "already cast a bonus-action spell" in play(save, "leveled", "enemy-cast", "magic-missile", fail=True)
    assert "First-level slots 0" in run("npc", save, "medic")


def action_and_movement(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=3")
    spell_result(save, "fight", "fight", "watch", 18, 1)
    spell_result(save, "action", "cast", "shocking-grasp watch", 18, 1, 1)
    assert actor_view(save, "worker")["action_spent"]
    result = spell_result(save, "bonus", "cast", "healing-word", 4)
    assert result["details"]["healing"]["restored"] == 5 and result["details"]["spell_slot_deltas"][0] == -1
    assert actor_view(save, "worker")["current"]
    play(save, "away", "step", "1,4")
    assert actor_view(save, "worker")["x"] == 1 and look(save)["hp"] == 8
    assert "already used your bonus action" in play(save, "bonus-again", "cast", "healing-word", fail=True)


def mixed_mass_healing(save):
    start_caster(save, 9)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-add", save, "medic", "Medic", "Willowbank", "archmage", "70", "0", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=3")
    spell_result(save, "fight", "fight", "watch,medic", 18, 1, 11)
    # Prevent the opposing mage from countering the setup cantrip. Its
    # third-level slot remains available for the healing spell.
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET reaction=0 WHERE npc_id='medic'")
    spell_result(save, "chilled", "cast", "chill-touch watch", 18, 16, 1, 1)
    assert actor_view(save, "watch")["healing_blocked"]
    requested = "mass-healing-word watch,self,player"
    assert "only once" in play(save, "duplicate", "enemy-cast", "mass-healing-word self,medic", fail=True)
    assert "Missing a manual d4" in play(save, "mass", "enemy-cast", requested, "--dice", "1", "4", fail=True)
    assert look(save)["hp"] == 3 and "HP 70/99" in run("npc", save, "medic")
    assert "Third-level slots 1" in run("npc", save, "medic")

    result = spell_result(save, "mass", "enemy-cast", requested, 1, 4, 3)
    mass = result["details"]["mass_healing"]
    assert mass["spell"] == "mass-healing-word" and mass["caster"] == "medic"
    assert [(row["target"], row["rolled_amount"], row["restored"], row["status"]) for row in mass["targets"]] == [
        ("watch", 6, 0, "blocked"), ("medic", 9, 9, "resolved"), ("worker", 8, 7, "resolved"),
    ]
    assert look(save)["hp"] == 10 and "HP 79/99" in run("npc", save, "medic")
    assert "Third-level slots 0" in run("npc", save, "medic")
    replay = spell_result(save, "mass", "enemy-cast", requested, 1, 4, 3)
    assert replay["replayed"] and replay["details"] == result["details"]


def full_burst_at_ninth_level(save):
    start_caster(save, 17)
    names = [f"guard-{i}-" + "a" * 55 for i in range(6)]
    for i, name in enumerate(names):
        run("npc-add", save, name, f"Guard {i}", "Willowbank", "guard", "1", "0", "0")
    spell_result(save, "fight", "fight", ",".join(names), 19, 1, 1, 1, 1, 1, 1)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=13,y=4 WHERE npc_id=?", (names[5],))
    assert "cannot reach that target" in play(save, "far", "cast", "mass-cure-wounds 3,4 " + names[5], fail=True)
    assert "can target up to 6" in play(save, "cap", "cast", "mass-healing-word self," + ",".join(names), fail=True)
    request = "mass-cure-wounds@9 3,4 self," + ",".join(names[:5])
    result = spell_result(save, "burst", "cast", request, *([2] * 42))
    assert len(result["rolls"]) == 42
    assert result["details"]["spell_slot_deltas"][8] == -1
    assert len(result["details"]["mass_healing"]["targets"]) == 6
    assert all(row["rolled_amount"] == 15 for row in result["details"]["mass_healing"]["targets"])
    assert "HP 11/11" in run("npc", save, names[0]) and "HP 1/11" in run("npc", save, names[5])
    assert not actor_view(save, "worker")["current"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-healing-spells-") as directory:
        root = Path(directory)
        ranged_recovery(root / "range.sqlite")
        action_and_movement(root / "bonus.sqlite")
        mixed_mass_healing(root / "mixed.sqlite")
        full_burst_at_ninth_level(root / "burst.sqlite")
    print("Healing spell targeting, ranged recovery, bonus actions, Chill Touch, and 42-die upcasting passed.")
