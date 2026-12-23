"""Check touch spell reach, melee attack rolls, upcasting, and damage defenses."""

from pathlib import Path
import tempfile

from clouds import position
from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def inflict_wounds(save):
    start_caster(save, 3)
    add_mage(save, 5)
    slots = look(save)["spell_slots"]
    assert "inflict-wounds" in look(save)["prepared_spells"].split(", ")
    assert "target within 5 feet" in play(
        save, "too-far", "cast", "inflict-wounds@2 mage", fail=True
    )
    assert look(save)["spell_slots"] == slots
    assert not actor_view(save, "worker")["action_spent"]

    # An adjacent foe would impose disadvantage on a ranged spell attack.
    position(save, "mage", 4, 4)
    faces = (19, 2, 4, 6, 8)
    cast = spell_result(save, "wounds", "cast", "inflict-wounds@2 mage", *faces)
    assert [roll["sides"] for roll in cast["rolls"]] == [20, 10, 10, 10, 10]
    assert "hits Wizard for 20 necrotic damage" in cast["message"]
    assert cast["details"]["spell_slot_deltas"] == [0, -1] + [0] * 7
    assert spell_result(save, "wounds", "cast", "inflict-wounds@2 mage", *faces)["replayed"]
    assert look(save)["spell_slots"] == [slots[0], slots[1] - 1, *slots[2:]]

    spell_result(save, "hold", "enemy-turn", "", 1)
    run("npc-defense", save, "mage", "necrotic", "resistance")
    resisted = spell_result(save, "resisted", "cast", "inflict-wounds mage", 19, 2, 4, 6)
    assert [roll["sides"] for roll in resisted["rolls"]] == [20, 10, 10, 10]
    assert "hits Wizard for 6 necrotic damage" in resisted["message"]
    assert resisted["details"]["spell_slot_deltas"] == [-1] + [0] * 8


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-inflict-wounds-") as directory:
        inflict_wounds(Path(directory) / "inflict-wounds.sqlite")
    print("Inflict Wounds touch reach, melee attack, upcasting, and resistance passed.")
