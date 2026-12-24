"""D2 evidence for existing roll boundaries. No optional modifier is simulated."""

import os
from pathlib import Path
import tempfile
from unittest.mock import patch

from conditions import marked
from direct_save_riders import consumed, modifier_state, opposing_modifiers, roll_sides
from hazards import add_mage
from healing import spell_result
from spell_slots import start_caster
from willowbank import play


def replay(save, result, *request):
    before = modifier_state(save)
    assert spell_result(save, result["id"], *request) == {**result, "replayed": True}
    assert modifier_state(save) == before


def compare_rolls(save, attack, face):
    # Two enemies mock the player and an ally marks Oak. Default turns
    # separate the player's roll from expiry at the end of their turn.
    opposing_modifiers(save)
    before = modifier_state(save)
    assert len(before[1]) == 3
    action, target = ("attack", "oak") if attack else ("cast", "vicious-mockery oak")
    # At the threshold an attack starts damage, while a save skips damage.
    success = face == 11
    if attack:
        faces = (2,) if success else ()
    else:
        faces = () if success else (2, 3)
    if faces:
        error = play(save, "roll", action, target, "--dice", str(face), fail=True)
        assert ("Missing a manual d6" if attack else "Missing a manual d4") in error
        assert modifier_state(save) == before

    request = (action, target, face, *faces)
    result = spell_result(save, "roll", *request)
    if attack:
        weapon = result["details"]["weapon_attack"]
        assert (weapon["attack_total"], weapon["target_ac"], weapon["hit"]) == (face + 5, 16, success)
        assert weapon["damage"] == (4 if success else 0)
        assert roll_sides(result) == ([20, 6] if success else [20])
        assert consumed(result) == [("mocked", "mage", "worker"), ("mocked", "other", "worker"),
                                    ("guiding-bolt", "bard", "oak")]
        assert not modifier_state(save)[1]
    else:
        saving = result["details"]["spell_save"]
        assert (saving["target"], saving["ability"], saving["total"], saving["dc"], saving["saved"]) == (
            "oak", "wis", face, 11, success)
        assert saving["damage"] == (0 if success else 5)
        assert roll_sides(result) == ([20] if success else [20, 4, 4])
        # Neither side spends an attack modifier on a saving throw.
        assert set(before[1]) <= set(modifier_state(save)[1])

    end = spell_result(save, "finish", "end-turn", "")
    expired = [(e["type"], e["condition"], e["source"], e["target"])
               for e in end["details"].get("condition_events", [])]
    assert expired == ([] if attack else [("condition-expired", "mocked", caster, "worker")
                                          for caster in ("mage", "other")])
    if not attack:
        if not success:
            # The new Mockery is Oak's. The mark affects attacks against Oak.
            response = spell_result(save, "reply", "enemy-melee", "", 19, 1)
            assert roll_sides(response) == [20, 20]
            assert consumed(response) == [("mocked", "worker", "oak")]
        assert len(modifier_state(save)[1]) == 1 and marked(save, "oak")

    replay(save, result, *request)
    replay(save, end, "end-turn", "")
    after = modifier_state(save)
    error = play(save, "roll", action, target, "--dice", "12", fail=True)
    assert "already belongs to a different action" in error and modifier_state(save) == after


def save_and_check(save):
    start_caster(save, 5)
    add_mage(save, 8)
    cast = spell_result(save, "roots", "cast", "entangle 8,4", 10)
    escape = spell_result(save, "try", "enemy-break-free", "", 10)
    # Same actor, ability, die, DC and total. Only the first is a save.
    for result, domain in ((cast, "save"), (escape, "check")):
        event = result["details"]["hazard_events"][-1]
        assert (event["target"], event[domain], event["total"], event["dc"]) == ("mage", "str", 10, 14)
        assert roll_sides(result) == [20]
    assert not cast["details"]["hazard_events"][-1]["saved"]
    assert not escape["details"]["hazard_events"][-1]["escaped"]
    replay(save, cast, "cast", "entangle 8,4", 10)
    replay(save, escape, "enemy-break-free", "", 10)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-modifier-timing-") as folder, patch.dict(os.environ):
        root = Path(folder)
        os.environ.pop("TREEDALE_TURN_MODE", None)
        for attack in (True, False):
            for face in (10, 11):
                compare_rolls(root / f"roll-{attack}-{face}.sqlite", attack, face)
        os.environ["TREEDALE_TURN_MODE"] = "classic"
        save_and_check(root / "entangle.sqlite")
    print("Attack and save thresholds, break-free checks, expiry, rollback and replay passed.")
