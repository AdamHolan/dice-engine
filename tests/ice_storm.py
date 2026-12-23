"""Exercise Ice Storm's existing damage and ground-area paths in one cast."""

from pathlib import Path
import tempfile

from clouds import position
from conditions import actor_view
from healing import spell_result
from smoke import PACK, run
from spell_slots import look, start_caster
from willowbank import play


def damaging_hail(save):
    start_caster(save, 9)
    run("npc-add", save, "mage", "Mage", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 8, 4)
    run("npc-defense", save, "mage", "cold", "resistance")
    spell_result(save, "ward", "cast", "shield-of-faith")
    spell_result(save, "pass", "end-turn", "")
    spell_result(save, "hold", "enemy-turn", "", 1)
    position(save, "mage", 8, 4)
    slots = look(save)["spell_slots"]
    assert "open square" in play(save, "bad-point", "cast", "ice-storm@5 16,4", fail=True)
    assert look(save)["spell_slots"] == slots

    faces = (1, 2, 4, 2, 2, 2, 3, 20)
    result = spell_result(save, "storm", "cast", "ice-storm@5 9,4", *faces)
    cast = result["details"]["area_cast"]
    assert cast["damage_parts"] == [
        {"damage_type": "bludgeoning", "pool": 7}, {"damage_type": "cold", "pool": 9},
    ]
    mage, = cast["targets"]
    assert mage["id"] == "mage" and mage["saved"] and mage["damage"] == 5
    assert mage["damage_parts"] == [
        {"damage_type": "bludgeoning", "damage": 3}, {"damage_type": "cold", "damage": 2},
    ]
    area, = result["details"]["hazard_events"]
    assert area["type"] == "created" and area["spell"] == "ice-storm"
    assert result["details"]["spell_slot_deltas"][4] == -1
    assert "HP 94/99" in run("npc", save, "mage")
    view = look(save)
    assert [6, 4] in view["difficult_cells"] and view["concentration"] == "Shield of Faith"
    replay = spell_result(save, "storm", "cast", "ice-storm@5 9,4", *faces)
    assert replay["replayed"] and replay["details"] == result["details"]

    # A visible target can leave the damaged area. The hail still affects movement.
    position(save, "mage", 15, 9)
    spell_result(save, "hold-after-storm", "enemy-turn", "")
    assert [6, 4] in look(save)["difficult_cells"]
    spell_result(save, "cross-hail", "step", "6,4")
    assert actor_view(save, "worker")["movement_feet"] == 5
    spell_result(save, "end-hail-turn", "end-turn", "")
    spell_result(save, "hail-expires", "enemy-turn", "")
    assert [6, 4] not in look(save)["difficult_cells"]


def empty_burst(save):
    start_caster(save, 7)
    run("npc-add", save, "guard", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "guard", 19, 1)
    position(save, "guard", 14, 9)
    result = spell_result(save, "hail", "cast", "ice-storm 8,2", 1, 1, 1, 1, 1, 1)
    assert result["details"]["area_cast"]["targets"] == []
    assert result["details"]["spell_slot_deltas"][3] == -1
    assert [8, 2] in look(save)["difficult_cells"]


if __name__ == "__main__":
    assert "mixed bludgeoning and cold" in run("spell", PACK, "ice-storm")
    with tempfile.TemporaryDirectory(prefix="treedale-ice-storm-") as directory:
        root = Path(directory)
        damaging_hail(root / "damage.sqlite")
        empty_burst(root / "empty.sqlite")
    print("Ice Storm typed damage, resistance, saves, replay, and timed hail passed.")
