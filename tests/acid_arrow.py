"""Check Acid Arrow through turn transitions, defenses and durable combat receipts."""

import json
from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def burn(source, target, rolled, damage):
    return {"spell": "acid-arrow", "source": source, "target": target,
            "damage_type": "acid", "rolled_amount": rolled, "damage": damage}


def upcast_against_resistance(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-defense", save, "mage", "acid", "resistance")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    assert "supported slot level" in play(save, "too-low", "cast", "acid-arrow@1 mage", fail=True)
    hit = spell_result(save, "hit", "cast", "melfs-acid-arrow@3 mage", 18, 16, 1, 2, 2, 2, 2)
    assert "4 acid damage" in hit["message"]
    assert hit["details"]["spell_slot_deltas"][2] == -1
    assert hit["details"]["delayed_damage"] == []
    assert "HP 95/99" in run("npc", save, "mage")
    assert actor_view(save, "mage")["acid_arrow_pending"]
    assert "Missing a manual d4" in play(save, "burn", "enemy-melee", "--dice", "1", "3", fail=True)
    assert actor_view(save, "mage")["acid_arrow_pending"]
    assert "HP 95/99" in run("npc", save, "mage")
    resolved = spell_result(save, "burn", "enemy-melee", "", 1, 3, 2, 2)
    assert resolved["details"]["delayed_damage"] == [burn("worker", "mage", 7, 3)]
    assert "3 delayed acid damage" in resolved["message"]
    assert "HP 92/99" in run("npc", save, "mage")
    assert not actor_view(save, "mage")["acid_arrow_pending"]
    assert json.loads(run("journal-json", save, "burn"))["details"] == resolved["details"]
    replay = spell_result(save, "burn", "enemy-melee", "", 1, 3, 2, 2)
    assert replay["replayed"] and replay["details"] == resolved["details"]
    assert "HP 92/99" in run("npc", save, "mage")

    splash = spell_result(save, "splash", "cast", "acid-arrow mage", 1, 2, 2, 2, 2, 1)
    assert "misses" in splash["message"] and "1 acid damage" in splash["message"]
    assert splash["details"]["spell_slot_deltas"][1] == -1
    assert not actor_view(save, "mage")["acid_arrow_pending"]
    assert spell_result(save, "after-miss", "enemy-melee", "", 1)["details"]["delayed_damage"] == []
    assert "HP 91/99" in run("npc", save, "mage")
    critical = spell_result(save, "critical", "cast", "acid-arrow mage", 20, 20, *([2] * 8))
    assert "critically hits Wizard for 8 acid damage" in critical["message"]
    resolved = spell_result(save, "critical-burn", "enemy-melee", "", 1, 2, 2)
    assert resolved["details"]["delayed_damage"] == [burn("worker", "mage", 4, 2)]


def break_concentration_after_round_wrap(save):
    start_caster(save, 5)
    with sqlite3.connect(save) as db:
        db.executescript("UPDATE play_state SET max_hp=40,hp=40;"
                         "ALTER TABLE npc_combatant DROP COLUMN acid_defense; ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified;"
                         "ALTER TABLE encounter_condition RENAME TO new_condition;"
                         "CREATE TABLE encounter_condition AS "
                         "SELECT encounter_id,source,target,kind,concentration,expires,expires_round,dc FROM new_condition;"
                         "DROP TABLE new_condition; PRAGMA user_version=28;")
    play(save, "ward", "cast", "shield-of-faith")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    spell_result(save, "pass", "end-turn", "")
    hit = spell_result(save, "enemy-arrow", "enemy-cast", "acid-arrow", 18, 16, 1, 1, 1, 1, 20)
    assert "Concentration holds" in hit["message"]
    assert hit["details"]["hp_delta"] == -4
    assert hit["details"]["delayed_damage"] == []
    assert look(save)["concentration"] == "Shield of Faith"
    assert actor_view(save, "worker")["acid_arrow_pending"]
    assert "Level 2 slots: 2" in run("npc", save, "mage")
    resolved = spell_result(save, "burn", "end-turn", "", 3, 2, 1)
    assert resolved["details"]["delayed_damage"] == [burn("mage", "worker", 5, 5)]
    assert resolved["details"]["hp_delta"] == -5
    assert "Concentration breaks" in resolved["message"]
    assert look(save)["hp"] == 31 and not look(save)["concentration"]
    assert not actor_view(save, "worker")["acid_arrow_pending"]
    spell_result(save, "wizard-misses", "enemy-melee", "", 1)
    assert spell_result(save, "next-turn", "end-turn", "")["details"]["delayed_damage"] == []
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)


def persists_after_caster_falls(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "2", "0", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,watch", 9, 18, 1)
    spell_result(save, "enemy-arrow", "enemy-cast", "acid-arrow", 18, 16, 1, 1, 1, 1)
    assert actor_view(save, "worker")["acid_arrow_pending"]
    resolved = spell_result(save, "kill-caster", "cast", "magic-missile mage", 1, 1, 1, 1, 1)
    assert resolved["details"]["delayed_damage"] == [burn("mage", "worker", 2, 2)]
    assert look(save)["hp"] == 4 and actor_view(save, "watch")["current"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-acid-arrow-") as directory:
        root = Path(directory)
        upcast_against_resistance(root / "resistance.sqlite")
        break_concentration_after_round_wrap(root / "concentration.sqlite")
        persists_after_caster_falls(root / "caster-falls.sqlite")
    print("Acid Arrow timing, damage, concentration, caster defeat, migration and action replay passed.")
