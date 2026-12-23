"""Check imported slot progression, preparation and high-level casting through saves."""

import json
from pathlib import Path
import sqlite3
import tempfile

from damage import cast_result
from smoke import BUNDLE, ROOT, run
from willowbank import play, remove_extended_spell_schema


def start_caster(save, level):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Reed", str(level), "14", "14", "18", "16", "12", "10", "perception")
    play(save, "arrive", "start", "caster")


def look(save):
    return json.loads(run("look-json", save))


def slot_progression(root):
    source = ROOT / "data/spell-slots.json"
    slots = json.loads(source.read_text())["full"]
    for level, expected in slots.items():
        save = root / f"caster-{level}.sqlite"
        start_caster(save, level)
        assert look(save)["spell_slots"] == expected + [0] * (9 - len(expected)), level


def preparation(save):
    start_caster(save, 9)
    assert "cone-of-cold" in look(save)["known_spells"]
    play(save, "put-away", "unprepare-spell", "cone-of-cold")
    assert "cone-of-cold" not in look(save)["prepared_spells"]
    assert "spellbook" in play(save, "unknown", "prepare-spell", "wish", fail=True)
    play(save, "put-away-ward", "unprepare-spell", "shield-of-faith")
    assert "not prepared" in play(save, "ward", "cast", "shield-of-faith", fail=True)
    play(save, "read-ward", "prepare-spell", "shield-of-faith")
    play(save, "ward", "cast", "shield-of-faith")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "19", "1")
    assert "not prepared" in play(save, "unready", "cast", "cone-of-cold 4,4", fail=True)
    assert "active combat" in play(save, "in-fight", "prepare-spell", "cone-of-cold", fail=True)
    assert look(save)["spell_slots"][4] == 1


def wizard_fight(save):
    start_caster(save, 9)
    play(save, "ward", "cast", "shield-of-faith")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    with sqlite3.connect(save) as db:
        remove_extended_spell_schema(db)
        db.execute("PRAGMA user_version=21")
    assert look(save)["spell_slots"][:5] == [3, 3, 3, 3, 1]
    assert "Third-level slots 1" in run("npc", save, "mage")
    run("npc-defense", save, "mage", "cold", "resistance")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    assert "Missing a manual d20" in play(save, "rollback", "cast", "cone-of-cold 4,4",
                                         "--dice", "1", *("2",) * 8, fail=True)
    assert look(save)["spell_slots"][4] == 1
    assert "Third-level slots 1  Reaction ready" in run("npc", save, "mage")
    player = cast_result(save, "cold", "cast", "cone-of-cold 4,4", 1, *([2] * 8), 20)
    assert player["spell_slot_deltas"][4] == -1
    area = player["area_cast"]
    assert area["slot_level"] == 5 and area["save_ability"] == "con" and area["damage_pool"] == 16
    assert area["targets"] == [{"id": "mage", "kind": "npc", "save_total": 21, "saved": True,
                               "cover": 0, "damage": 4}]
    assert look(save)["spell_slots"][4] == 0
    assert "Third-level slots 0" in run("npc", save, "mage")
    assert "Level 9 slots: 1" in run("npc", save, "mage")
    # Keep the first cast's concentration and pay for the NPC's ninth-level upcast.
    enemy = cast_result(save, "wizard-cold", "enemy-cast", "cone-of-cold@9 3,4", *([1] * 12), 20, 20)
    assert enemy["area_cast"]["slot_level"] == 9 and enemy["area_cast"]["damage_pool"] == 12
    assert enemy["area_cast"]["targets"][0]["save_total"] == 24 and enemy["hp_delta"] == -6
    assert "Level 9 slots: 0" in run("npc", save, "mage")
    assert "no fifth-level" in play(save, "exhausted", "cast", "cone-of-cold 4,4", fail=True)
    assert "withdraw to Willowbank Granary" in play(save, "retreat", "withdraw", "Willowbank Granary")
    play(save, "rest", "long-rest")
    assert look(save)["spell_slots"][:5] == [4, 3, 3, 3, 1]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-spell-slots-") as directory:
        root = Path(directory)
        slot_progression(root)
        preparation(root / "prepared.sqlite")
        wizard_fight(root / "wizard.sqlite")
    print("Full-caster slot progression, preparation, spent-slot migration, and high-level area combat passed.")
