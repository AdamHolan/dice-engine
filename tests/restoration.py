"""Check shared condition removal, casting costs and journal results."""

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


def lesser_removes_hold(save):
    start_caster(save, 9)
    idle = spell_result(save, "idle", "cast", "lesser-restoration")["details"]
    assert idle["restoration"]["status"] == "no-effect" and idle["spell_slot_deltas"][1] == -1
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 9, 18)
    spell_result(save, "hold", "enemy-cast", "hold-person", 1)
    assert actor_view(save, "worker")["paralyzed"]
    spell_result(save, "repeat", "end-turn", "", 1)
    freed = spell_result(save, "free", "enemy-cast", "lesser-restoration player")["details"]
    assert freed["restoration"]["status"] == "restored"
    assert freed["restoration"]["caster_kind"] == "npc" and freed["restoration"]["target"] == "worker"
    assert freed["condition_events"][0]["type"] == "condition-restored"
    assert not actor_view(save, "worker")["paralyzed"]
    assert "Level 2 slots: 1" in run("npc", save, "mage")
    spell_result(save, "hold-mage", "cast", "hold-person mage", 1)
    spell_result(save, "mage-repeat", "enemy-turn", "", 1)
    assert look(save)["concentration"] == "Hold Person"
    freed = spell_result(save, "free-mage", "cast", "lesser-restoration mage")["details"]
    assert freed["restoration"]["target_kind"] == "npc"
    assert freed["restoration"]["status"] == "restored" and not look(save)["concentration"]
    assert not actor_view(save, "mage")["paralyzed"]


def greater_during_combat(save):
    start_caster(save, 13)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "provision", "grant-item", "Diamond Dust|2|50 gp")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "70", "0", "0")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    spell_result(save, "stone", "cast", "flesh-to-stone mage", 1)
    for i in range(3):
        if i:
            spell_result(save, f"pass-{i}", "end-turn", "")
        spell_result(save, f"repeat-{i}", "enemy-melee", "", 18, 1, 1)
    assert actor_view(save, "mage")["petrified"]
    lesser = spell_result(save, "too-weak", "cast", "lesser-restoration mage")["details"]
    assert lesser["restoration"]["status"] == "no-effect" and actor_view(save, "mage")["petrified"]
    spell_result(save, "skip", "enemy-turn", "")
    greater = spell_result(save, "free", "cast", "greater-restoration mage")["details"]
    assert greater["restoration"]["status"] == "restored"
    assert greater["restoration"]["material_units"] == 2 and greater["restoration"]["material_copper"] == 0
    assert greater["spell_slot_deltas"][4] == -1
    assert greater["condition_events"][0]["type"] == "condition-restored"
    assert not actor_view(save, "mage")["petrified"] and not look(save)["concentration"]
    assert "HP 70/99" in run("npc", save, "mage")
    assert "Diamond Dust" not in run("inventory", save)


def greater_outside_combat(save):
    start_caster(save, 9)
    with patch.dict(os.environ, {"TREEDALE_PACK": str(PACK)}):
        play(save, "provision", "grant-item", "Diamond Dust|1|50 gp")
    run("npc-add", save, "statue", "Statue", "Willowbank", "guard")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE npc_combatant SET petrified=1,hp=5 WHERE id='statue'")
        db.execute("UPDATE play_state SET copper=4999")
    assert "requires Diamond Dust" in play(save, "free", "cast", "greater-restoration statue", fail=True)
    assert "Diamond Dust" in run("inventory", save)
    assert look(save)["spell_slots"][4] == 1
    assert "Petrified." in run("npc", save, "statue")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper FROM play_state").fetchone() == (4999,)
        db.execute("UPDATE play_state SET copper=5000")
    result = spell_result(save, "free", "cast", "greater-restoration statue")
    detail = result["details"]["restoration"]
    assert detail["status"] == "restored" and detail["condition"] == "petrified"
    assert detail["material_units"] == 1 and detail["material_copper"] == 5000
    assert look(save)["spell_slots"][4] == 0
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper FROM play_state").fetchone() == (0,)
    npc = run("npc", save, "statue")
    assert "Petrified." not in npc and "HP 5/" in npc
    replay = spell_result(save, "free", "cast", "greater-restoration statue")
    assert replay["replayed"] and replay["details"] == result["details"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-restoration-") as directory:
        root = Path(directory)
        lesser_removes_hold(root / "lesser.sqlite")
        greater_during_combat(root / "combat.sqlite")
        greater_outside_combat(root / "outside.sqlite")
    print("Restoration condition removal, touch casting, components, rollback and replay passed.")
