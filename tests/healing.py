"""Check healing interdiction, touch reach, resource spending, and combat recovery."""

import json
from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view, turn
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def spell_result(save, turn_id, action, target, *faces):
    dice = ("--dice", *map(str, faces)) if faces else ()
    return json.loads(run("play-json", save, turn_id, "worker", action, target, *dice))


def npc_healing_blocked(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-defense", save, "mage", "necrotic", "resistance")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    chilled = spell_result(save, "chill", "cast", "chill-touch mage", 18, 16, 4, 4)
    assert "4 necrotic damage" in chilled["message"]
    assert actor_view(save, "mage")["healing_blocked"]

    assert "Missing a manual d8" in play(save, "incomplete", "enemy-cast", "cure-wounds@2", "--dice", "8", fail=True)
    assert "First-level slots 1" in run("npc", save, "mage")
    assert "Level 2 slots: 3" in run("npc", save, "mage")
    assert actor_view(save, "mage")["healing_blocked"]

    blocked = spell_result(save, "blocked", "enemy-cast", "cure-wounds", 8)["details"]
    assert blocked["healing"] == {
        "spell": "cure-wounds", "caster": "mage", "target": "mage", "slot_level": 1,
        "rolled_amount": 13, "restored": 0, "status": "blocked", "caster_kind": "npc", "target_kind": "npc",
    }
    healing_event, = [event for event in blocked["rule_events"] if event["type"] == "healing"]
    assert healing_event["rule"] == "cure-wounds"
    assert healing_event["target"] == {"kind": "npc", "id": "mage"}
    assert "First-level slots 0" in run("npc", save, "mage") and "HP 95/99" in run("npc", save, "mage")
    assert not actor_view(save, "mage")["healing_blocked"]
    assert [evt["type"] for evt in blocked["condition_events"]] == ["condition-expired"]
    restored = spell_result(save, "now-heal", "cast", "cure-wounds@2 mage", 4, 4)["details"]
    assert restored["healing"]["rolled_amount"] == 9 and restored["healing"]["restored"] == 4
    assert restored["rule_events"][-1]["rule"] == "cure-wounds"
    assert restored["spell_slot_deltas"][1] == -1 and "HP 99/99" in run("npc", save, "mage")
    replay = spell_result(save, "now-heal", "cast", "cure-wounds@2 mage", 4, 4)
    assert replay["replayed"] and replay["details"] == restored


def player_healing_blocked(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "mage,watch", "--dice", "18", "9", "1")
    play(save, "pass", "end-turn")
    # The adjacent player imposes disadvantage on the wizard's ranged cantrip.
    turn(save, "chilled", "enemy-cast", "chill-touch", 18, 16, 1, 1, 1, 1)
    play(save, "guard-waits", "enemy-turn")
    assert look(save)["hp"] == 6 and actor_view(save, "worker")["healing_blocked"]
    assert "within 5 feet" in play(save, "far-away", "cast", "cure-wounds watch", fail=True)
    assert look(save)["spell_slots"][0] == 4
    blocked = spell_result(save, "self-blocked", "cast", "cure-wounds", 8)["details"]
    assert blocked["healing"]["status"] == "blocked" and blocked["hp_delta"] == 0
    assert blocked["spell_slot_deltas"][0] == -1
    assert blocked["rule_events"][-1]["target"] == {"kind": "player", "id": "worker"}
    restored = spell_result(save, "mage-heals", "enemy-cast", "cure-wounds player", 6)["details"]
    assert restored["healing"]["restored"] == 4 and restored["hp_delta"] == 4
    assert restored["rule_events"][-1]["source"] == {"kind": "npc", "id": "mage"}
    assert restored["rule_events"][-1]["target"] == {"kind": "player", "id": "worker"}
    assert look(save)["hp"] == 10


def death_save_and_recovery(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=2 WHERE id=1")
    play(save, "fight", "fight", "mage,watch", "--dice", "9", "18", "1")
    turn(save, "down", "enemy-cast", "chill-touch", 18, 16, 1, 1, 1, 1)
    assert look(save)["hp"] == 0 and actor_view(save, "worker")["healing_blocked"]
    assert "Chill Touch prevents the HP recovery" in play(save, "natural-twenty", "death-save", "--dice", "20")
    assert "Death saves: 1 successes" in run("look", save)
    play(save, "guard-waits", "enemy-turn")
    assert not actor_view(save, "worker")["healing_blocked"]
    restored = spell_result(save, "rescue", "enemy-cast", "cure-wounds player", 3)["details"]
    assert restored["healing"]["restored"] == 8 and look(save)["hp"] == 8
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT death_successes,death_failures FROM play_state").fetchone() == (0, 0)


def negative_modifier_floor(save):
    start_caster(save, 3)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE actor SET wis=8 WHERE id='worker'")
        db.execute("UPDATE play_state SET hp=1 WHERE id=1")
    result = spell_result(save, "minimum", "cast", "cure-wounds self", 1)["details"]
    assert result["healing"]["rolled_amount"] == 0 and result["healing"]["restored"] == 0
    assert result["rule_events"][-1]["rule"] == "cure-wounds"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-healing-") as directory:
        root = Path(directory)
        npc_healing_blocked(root / "npc.sqlite")
        player_healing_blocked(root / "player.sqlite")
        death_save_and_recovery(root / "recovery.sqlite")
        negative_modifier_floor(root / "negative-modifier.sqlite")
    print("Chill Touch, Cure Wounds, healing caps, spell spending, and blocked death-save recovery passed.")
