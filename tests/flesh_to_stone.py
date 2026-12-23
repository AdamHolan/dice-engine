"""Exercise save tallies and lasting petrification through player and NPC turns."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def tally(result, event):
    row = next(row for row in result["details"]["condition_events"] if row["type"] == event)
    return row["successes"], row["failures"]


def player_casts(save):
    start_caster(save, 13)
    assert "flesh-to-stone" in look(save)["prepared_spells"]
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE play_state DROP COLUMN petrified;"
                         "ALTER TABLE npc_combatant DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; PRAGMA user_version=31;")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    deadline = look(save)["seconds"] + 60
    initial = spell_result(save, "stone", "cast", "flesh-to-stone mage", 1)
    assert initial["details"]["spell_slot_deltas"][5] == -1
    assert tally(initial, "condition-applied") == (0, 0)
    assert [(event["rule"], event["type"]) for event in initial["details"]["rule_events"]] == [
        ("flesh-to-stone", "saving-throw"), ("flesh-to-stone", "save-condition-resolved"),
    ]
    assert actor_view(save, "mage")["restrained"] and actor_view(save, "mage")["movement_feet"] == 0
    assert actor_view(save, "mage")["reaction_available"]
    assert "cannot leave" in play(save, "escape", "enemy-escape", "Willowbank Granary", fail=True)
    first = spell_result(save, "first", "enemy-melee", "", 18, 1, 1)
    assert "misses" in first["message"] and tally(first, "condition-save-failed") == (0, 1)
    replay = spell_result(save, "first", "enemy-melee", "", 18, 1, 1)
    assert replay["replayed"] and replay["details"] == first["details"]

    # The mage saves against Fireball with disadvantage while restrained.
    fire = spell_result(save, "fire", "cast", "fireball 8,4", *([1] * 8), 20, 1)["details"]
    assert fire["area_cast"]["targets"][0]["damage"] == 8
    success = spell_result(save, "success", "enemy-melee", "", 18, 1, 20)
    assert tally(success, "condition-save-succeeded") == (1, 1)
    for i in (2, 3):
        spell_result(save, f"pass-{i}", "end-turn", "")
        failed = spell_result(save, f"fail-{i}", "enemy-melee", "", 18, 1, 1)
        assert tally(failed, "condition-save-failed") == (1, i)
    assert tally(failed, "condition-petrified") == (1, 3)
    assert [(event["rule"], event["type"], event.get("stage"))
            for event in failed["details"]["rule_events"]] == [
        ("flesh-to-stone", "repeat-save-resolved", None),
        ("flesh-to-stone", "condition-transitioned", "petrified"),
    ]
    assert look(save)["concentration"] == "Flesh to Stone"
    mage = actor_view(save, "mage")
    assert mage["petrified"] and not mage["restrained"] and not mage["reaction_available"]

    # The statue automatically fails the Dexterity save and resists the fire.
    fire = spell_result(save, "fire-statue", "cast", "fireball 8,4", *([1] * 8))["details"]
    statue = fire["area_cast"]["targets"][0]
    assert statue["save_total"] is None and statue["damage"] == 4
    assert "can only end" in play(save, "swing", "enemy-melee", fail=True)
    spell_result(save, "skip-statue", "enemy-turn", "")
    rounds_remaining = (deadline - look(save)["seconds"]) // 6
    for round_number in range(rounds_remaining):
        spell_result(save, f"hold-{round_number}", "end-turn", "")
        elapsed = spell_result(save, f"skip-{round_number}", "enemy-turn", "")
    assert tally(elapsed, "condition-petrification-permanent") == (1, 3)
    assert not look(save)["concentration"]
    assert "withdraw to Willowbank Granary" in play(save, "withdraw", "withdraw", "Willowbank Granary")
    assert "Petrified." in run("npc", save, "mage") and "HP 87/99" in run("npc", save, "mage")
    assert "journey needs" in run("npc-schedule", save, "mage", "Willowbank Granary", "0", fail=True)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)


def player_breaks_free(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 9, 18)
    spell_result(save, "stone", "enemy-cast", "flesh-to-stone", 1)
    assert actor_view(save, "worker")["restrained"]
    assert "remaining movement" in play(save, "step", "step", "2,4", fail=True)
    for i, face in enumerate((20, 1, 20, 20)):
        if i:
            spell_result(save, f"miss-{i}", "enemy-melee", "", 1, 1)
        result = spell_result(save, f"repeat-{i}", "end-turn", "", face)
        assert look(save)["petrified"] is False
        assert actor_view(save, "worker")["restrained"] == (i < 3)
    assert tally(result, "condition-saved") == (3, 1)

    # A new cast starts at zero, and a failed concentration check on the mage
    # frees the player before their repeat save would be due.
    initial = spell_result(save, "stone-again", "enemy-cast", "flesh-to-stone@7", 1)
    assert tally(initial, "condition-applied") == (0, 0)
    hit = spell_result(save, "hit", "cast", "magic-missile mage", 1, 1, 1, 1)
    assert tally(hit, "condition-concentration-ended") == (0, 0)
    assert not actor_view(save, "worker")["restrained"]


def archmage_petrifies_player(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 9, 18)
    spell_result(save, "stone", "enemy-cast", "flesh-to-stone", 1)
    for i in range(3):
        if i:
            spell_result(save, f"miss-{i}", "enemy-melee", "", 1, 1)
        result = spell_result(save, f"repeat-{i}", "end-turn", "", 1)
    assert tally(result, "condition-petrified") == (0, 3)
    assert look(save)["petrified"] and actor_view(save, "worker")["petrified"]
    hit = spell_result(save, "hit-stone", "enemy-melee", "", 1, 18, 4)
    assert hit["details"]["hp_delta"] == -3
    assert "can only end" in play(save, "move", "step", "2,4", fail=True)
    spell_result(save, "wait-turn", "end-turn", "")
    broken = spell_result(save, "mage-replaces-focus", "enemy-cast", "phantasmal-killer", 20)
    assert tally(broken, "condition-concentration-ended") == (0, 3)
    assert not look(save)["petrified"] and not actor_view(save, "worker")["petrified"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-stone-") as directory:
        root = Path(directory)
        player_casts(root / "player.sqlite")
        player_breaks_free(root / "escape.sqlite")
        archmage_petrifies_player(root / "archmage.sqlite")
    print("Flesh to Stone save tallies, restraint, concentration, petrification and migration passed.")
