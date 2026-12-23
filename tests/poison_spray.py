"""Check Poison Spray range, cantrip scaling, and save outcomes."""

from pathlib import Path
import tempfile

from clouds import position
from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from smoke import PACK, run
from spell_slots import look, start_caster
from willowbank import play


def poison_spray(save):
    start_caster(save, 5)
    add_mage(save, 6)
    before = look(save)
    assert "poison-spray" in before["prepared_spells"].split(", ")
    assert "failed Constitution save" in run("spell", PACK, "poison-spray")

    # Reed starts at (3, 4). The 15-foot target fails validation before dice or an action are spent.
    assert "within 10 feet" in play(save, "range", "cast", "poison-spray mage", fail=True)
    position(save, "mage", 5, 4)
    assert actor_view(save, "mage")["visible_to_player"]

    failed = spell_result(save, "failed-save", "cast", "poison-spray mage", 1, 12, 10)
    details = failed["details"]
    assert details["spell_save"] == {
        "spell": "poison-spray", "caster": "worker", "target": "mage",
        "caster_kind": "player", "target_kind": "npc", "ability": "con",
        "candidates": [{"target": {"kind": "npc", "id": "mage"},
                        "decision": "selected", "result_index": 0}],
        "dc": 14, "damage_type": "poison", "status": "resolved", "total": 2,
        "saved": False, "cover": 0, "damage": 22,
        "targets": [{"target": "mage", "target_kind": "npc", "total": 2,
                     "saved": False, "cover": 0, "damage": 22}],
    }
    assert [roll["sides"] for roll in failed["rolls"]] == [20, 12, 12]
    assert details["spell_slot_deltas"] == [0] * 9

    spell_result(save, "hold", "enemy-turn", "")
    passed = spell_result(save, "successful-save", "cast", "poison-spray mage", 20)
    receipt = passed["details"]["spell_save"]
    assert receipt["saved"] and receipt["damage"] == 0
    assert [roll["sides"] for roll in passed["rolls"]] == [20]
    assert look(save)["spell_slots"] == before["spell_slots"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-poison-spray-") as directory:
        poison_spray(Path(directory) / "poison-spray.sqlite")
    print("Poison Spray range, scaled damage, Constitution saves, and slot accounting passed.")
