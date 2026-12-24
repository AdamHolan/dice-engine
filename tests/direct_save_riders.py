"""Verify clustered direct saves and a spent or expired failed-save rider."""

import os
from pathlib import Path
import sqlite3
import sys
import tempfile
from unittest.mock import patch

import smoke

from clouds import position
from conditions import actor_view, guiding_cancels_disadvantage, guiding_consumed_on_miss, guiding_opportunity_attack
from effect_identity import durable
from healing import spell_result
from scorching_ray import setup_targets
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def roll_sides(result):
    return [roll["sides"] for roll in result["rolls"]]


def condition_events(result):
    return [(event["type"], event["condition"], event["target"])
            for event in result["details"].get("condition_events", [])]


def hold_pair(save, label):
    spell_result(save, label + "-oak", "enemy-turn", "")
    spell_result(save, label + "-pine", "enemy-turn", "")


def acid_splash(save):
    start_caster(save, 5)
    setup_targets(save, ["oak", "pine"])
    spell_result(save, "reposition", "step", "1,4")
    slots = look(save)["spell_slots"]
    assert "acid-splash" in look(save)["prepared_spells"].split(", ")

    position(save, "oak", 13, 4)
    position(save, "pine", 14, 4)
    assert "within 60 feet" in play(
        save, "too-far", "cast", "acid-splash oak,pine", fail=True
    )
    # Malformed declarations reject before any action, slot, or journal mutation.
    before_malformed = look(save)
    with sqlite3.connect(save) as db:
        journal_before_malformed = db.execute("SELECT count(*) FROM game_event").fetchone()
    for command_id, declaration in (("empty-target", "acid-splash oak,"),
                                    ("empty-middle", "acid-splash oak,,pine"),
                                    ("leading-empty", "acid-splash ,pine")):
        assert play(save, command_id, "cast", declaration, fail=True)
        assert look(save) == before_malformed
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT count(*) FROM game_event").fetchone() == journal_before_malformed
    position(save, "pine", 11, 4)
    assert "within 5 feet" in play(
        save, "not-clustered", "cast", "acid-splash oak,pine", fail=True
    )
    assert play(save, "duplicate", "cast", "acid-splash oak,oak", fail=True)
    assert not actor_view(save, "worker")["action_spent"]

    position(save, "pine", 12, 4)
    run("npc-defense", save, "oak", "acid", "resistance")
    before = look(save)
    with sqlite3.connect(save) as db:
        journal_before = db.execute("SELECT count(*) FROM game_event").fetchone()
    assert "Missing a manual d6" in play(save, "both-fail", "cast", "acid-splash oak,pine",
                                        "--dice", "1", "2", "5", fail=True)
    assert look(save) == before
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM game_event").fetchone() == journal_before
    result = spell_result(save, "both-fail", "cast", "acid-splash oak,pine", 1, 2, 5, 6)
    assert roll_sides(result) == [20, 20, 6, 6]
    events = result["details"]["rule_events"]
    assert [(event["type"], event["target"]["id"]) for event in events] == [
        ("saving-throw", "oak"), ("saving-throw", "pine"), ("damage", "oak"), ("damage", "pine"),
    ]
    assert [event["amount"] for event in events[2:]] == [5, 11]
    replay = spell_result(save, "both-fail", "cast", "acid-splash oak,pine", 1, 2, 5, 6)
    assert replay["replayed"] and replay["details"] == result["details"]
    receipt = result["details"]["spell_save"]
    assert receipt["spell"] == "acid-splash" and receipt["ability"] == "dex"
    assert receipt["candidates"] == [
        {"target": {"kind": "npc", "id": "oak"}, "decision": "selected", "result_index": 0},
        {"target": {"kind": "npc", "id": "pine"}, "decision": "selected", "result_index": 1},
    ]
    assert [(target["target"], target["target_kind"], target["saved"], target["damage"])
            for target in receipt["targets"]] == [
                ("oak", "npc", False, 5), ("pine", "npc", False, 11),
            ]
    assert result["details"]["event_ownership"] == [
        {"parent": {"collection": "spell_save", "index": 0},
         "child": {"collection": "spell_save_targets", "index": 0}},
        {"parent": {"collection": "spell_save_targets", "index": 0},
         "child": {"collection": "rule_events", "index": 0}},
        {"parent": {"collection": "spell_save", "index": 0},
         "child": {"collection": "spell_save_targets", "index": 1}},
        {"parent": {"collection": "spell_save_targets", "index": 1},
         "child": {"collection": "rule_events", "index": 1}},
        {"parent": {"collection": "spell_save_targets", "index": 0},
         "child": {"collection": "rule_events", "index": 2}},
        {"parent": {"collection": "spell_save_targets", "index": 1},
         "child": {"collection": "rule_events", "index": 3}},
    ]
    # Pine lies between Reed and Oak and provides half cover on Oak's Dexterity save.
    assert [(target["cover"], target["total"]) for target in receipt["targets"]] == [(2, 5), (0, 4)]
    assert result["details"]["spell_slot_deltas"] == [0] * 9

    hold_pair(save, "after-fail")
    split = spell_result(save, "split", "cast", "acid-splash oak,pine", 20, 1, 2, 3)
    assert roll_sides(split) == [20, 20, 6, 6]
    assert [(event["type"], event["target"]["id"]) for event in split["details"]["rule_events"]] == [
        ("saving-throw", "oak"), ("saving-throw", "pine"), ("damage", "pine"),
    ]
    assert [(target["saved"], target["damage"])
            for target in split["details"]["spell_save"]["targets"]] == [(True, 0), (False, 5)]

    hold_pair(save, "after-split")
    passed = spell_result(save, "both-pass", "cast", "acid-splash oak,pine", 20, 20)
    assert roll_sides(passed) == [20, 20]
    assert [event["type"] for event in passed["details"]["rule_events"]] == ["saving-throw", "saving-throw"]
    assert all(target["saved"] and target["damage"] == 0
               for target in passed["details"]["spell_save"]["targets"])

    hold_pair(save, "after-pass")
    single = spell_result(save, "one-target", "cast", "acid-splash pine", 1, 1, 3)
    assert roll_sides(single) == [20, 6, 6]
    flat = single["details"]["spell_save"]
    assert flat["target"] == "pine" and flat["damage"] == 4
    result, = flat["targets"]
    assert (result["target"], result["target_kind"], result["saved"], result["damage"]) == (
        "pine", "npc", False, 4,
    )
    assert flat["candidates"] == [
        {"target": {"kind": "npc", "id": "pine"}, "decision": "selected", "result_index": 0},
    ]
    assert look(save)["spell_slots"] == slots


def npc_acid_splash(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "worker", "Allied Guard", "Willowbank", "guard")
    run("npc-side", save, "worker", "party")
    spell_result(save, "fight", "fight", "mage,worker", 19, 11, 1)
    position(save, "mage", 9, 4)
    position(save, "worker", 3, 5)
    spell_result(save, "pass", "end-turn", "")
    result = spell_result(save, "splash", "npc-cast", "acid-splash player:worker,npc:worker", 20, 1, 1, 1, 1, 1)
    assert roll_sides(result) == [20, 20, 6, 6, 6, 6]
    receipt = result["details"]["spell_save"]
    assert receipt["caster_kind"] == "npc" and receipt["caster"] == "mage"
    assert [(target["target"], target["target_kind"]) for target in receipt["targets"]] == [
        ("worker", "player"), ("worker", "npc"),
    ]
    assert receipt["candidates"] == [
        {"target": {"kind": "player", "id": "worker"}, "decision": "selected", "result_index": 0},
        {"target": {"kind": "npc", "id": "worker"}, "decision": "selected", "result_index": 1},
    ]
    assert [(target["target"], target["saved"], target["damage"]) for target in receipt["targets"]] == [
        ("worker", True, 0), ("worker", False, 4),
    ]
    assert result["details"]["hp_delta"] == 0


def acid_splash_determinism(root):
    """Identical direct-save inputs produce identical receipts and durable state."""
    outcomes = []
    for name in ("first", "second"):
        save = root / f"acid-determinism-{name}.sqlite"
        start_caster(save, 5)
        setup_targets(save, ["oak", "pine"])
        spell_result(save, "reposition", "step", "1,4")
        position(save, "oak", 9, 4)
        position(save, "pine", 10, 4)
        result = spell_result(save, "same-cast", "cast", "acid-splash oak,pine", 1, 2, 5, 6)
        with sqlite3.connect(save) as db:
            durable = (
                db.execute("SELECT hp, slots_one FROM play_state WHERE id=1").fetchone(),
                db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
            )
        outcomes.append((result["rolls"], result["details"], durable))
    assert outcomes[0] == outcomes[1]


def mockery_expires(save):
    start_caster(save, 5)
    setup_targets(save, ["oak"])
    assert "vicious-mockery" in look(save)["prepared_spells"].split(", ")
    before = look(save)
    assert "Missing a manual d4" in play(save, "mock", "cast", "vicious-mockery oak",
                                        "--dice", "1", "3", fail=True)
    assert look(save) == before
    applied = spell_result(save, "mock", "cast", "vicious-mockery oak", 1, 3, 4)
    receipt = applied["details"]["spell_save"]
    assert receipt["ability"] == "wis" and receipt["damage_type"] == "psychic"
    assert not receipt["saved"] and receipt["damage"] == 7
    assert roll_sides(applied) == [20, 4, 4]
    assert condition_events(applied) == [("condition-applied", "mocked", "oak")]
    assert applied["details"]["condition_events"][0]["total"] == receipt["total"]
    assert applied["details"]["event_ownership"] == [
        {"parent": {"collection": "spell_save", "index": 0},
         "child": {"collection": "spell_save_targets", "index": 0}},
        {"parent": {"collection": "spell_save_targets", "index": 0},
         "child": {"collection": "rule_events", "index": 0}},
        {"parent": {"collection": "spell_save_targets", "index": 0},
         "child": {"collection": "rule_events", "index": 1}},
        {"parent": {"collection": "spell_save_targets", "index": 0},
         "child": {"collection": "condition_events", "index": 0}},
        {"parent": {"collection": "spell_save_targets", "index": 0},
         "child": {"collection": "rule_events", "index": 2}},
    ]
    saving_throw, damage, mockery = applied["details"]["rule_events"]
    assert saving_throw["type"] == "saving-throw" and saving_throw["ability"] == "wis"
    assert damage["type"] == "damage" and damage["damage_type"] == "psychic"
    assert mockery["type"] == "condition-applied" and mockery["condition"] == "mocked"
    replay = spell_result(save, "mock", "cast", "vicious-mockery oak", 1, 3, 4)
    assert replay["replayed"] and replay["details"] == applied["details"]

    held = spell_result(save, "wait", "enemy-turn", "")
    assert condition_events(held) == [("condition-expired", "mocked", "oak")]
    passed = spell_result(save, "resists", "cast", "vicious-mockery oak", 20)
    assert passed["details"]["spell_save"]["saved"]
    assert roll_sides(passed) == [20] and condition_events(passed) == []
    saving_throw, = passed["details"]["rule_events"]
    assert saving_throw["type"] == "saving-throw" and saving_throw["saved"]


def mockery_spent_on_opportunity_attack(save):
    start_caster(save, 5)
    run("npc-add", save, "bard", "Allied Bard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-side", save, "bard", "party")
    run("npc-add", save, "oak", "Oak Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "bard,oak", 10, 19, 1)
    position(save, "bard", 8, 4)
    position(save, "oak", 4, 4)

    mock = spell_result(save, "ally-mocks", "npc-cast", "vicious-mockery npc:oak", 1, 1, 1, 1, 1)
    assert condition_events(mock) == [("condition-applied", "mocked", "oak")]
    retreat = spell_result(save, "leave-reach", "step", "1,4", 19, 1)
    assert "Oak Guard opportunity attack misses" in retreat["message"]
    assert roll_sides(retreat) == [20, 20]
    assert condition_events(retreat) == [("condition-consumed", "mocked", "oak")]
    assert spell_result(save, "leave-reach", "step", "1,4", 19, 1)["replayed"]

    spell_result(save, "back-in-reach", "step", "3,4")
    spell_result(save, "player-done", "end-turn", "")
    melee = spell_result(save, "ordinary-attack", "enemy-melee", "", 1)
    assert roll_sides(melee) == [20] and condition_events(melee) == []


def modifier_state(save):
    with sqlite3.connect(save) as db:
        conditions = db.execute("SELECT * FROM encounter_condition ORDER BY source,target,kind").fetchall()
    return durable(save), conditions


def opposing_modifiers(save, reaction=False):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Mage", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "bard", "Bard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-side", save, "bard", "party")
    run("npc-add", save, "oak", "Oak Guard", "Willowbank", "guard")
    if reaction:
        spell_result(save, "fight", "fight", "mage,bard,oak", 9, 19, 15, 1)
    else:
        run("npc-add", save, "other", "Other", "Willowbank", "archmage", "99", "0", "0")
        spell_result(save, "fight", "fight", "mage,other,bard,oak", 9, 19, 16, 13, 1)
        position(save, "other", 11, 4)
    position(save, "mage", 9, 4)
    position(save, "bard", 9, 7)
    position(save, "oak", 4, 4)
    if reaction:
        spell_result(save, "mark", "npc-cast", "guiding-bolt player:worker", 19, 1, 1, 1, 1)
        spell_result(save, "mock", "npc-cast", "vicious-mockery npc:oak", 1, 1, 1, 1, 1)
    else:
        for caster in ("mage", "other"):
            spell_result(save, caster, "npc-cast", "vicious-mockery player:worker", 1, 1, 1, 1, 1)
        spell_result(save, "mark", "npc-cast", "guiding-bolt npc:oak", 19, 1, 1, 1, 1)


def consumed(result):
    events = result["details"]["condition_events"]
    assert all(e["type"] == "condition-consumed" for e in events)
    return [(e["condition"], e["source"], e["target"]) for e in events]


def cancelled_attack(save):
    opposing_modifiers(save)
    before = modifier_state(save)
    assert len(before[1]) == 3
    assert "beyond melee reach" in play(save, "far", "attack", "mage", fail=True)
    assert modifier_state(save) == before
    # Selection and consumption have happened by the time the damage die fails.
    assert "Missing a manual d6" in play(save, "swing", "attack", "oak", "--dice", "18", fail=True)
    assert modifier_state(save) == before
    result = spell_result(save, "swing", "attack", "oak", 1)
    assert roll_sides(result) == [20] and "misses" in result["message"]
    assert consumed(result) == [("mocked", "mage", "worker"), ("mocked", "other", "worker"),
                                ("guiding-bolt", "bard", "oak")]
    after = modifier_state(save)
    assert not after[1]
    assert spell_result(save, "swing", "attack", "oak", 1) == {**result, "replayed": True}
    assert "already belongs to a different action" in play(save, "swing", "attack", "oak", "--dice", "2", fail=True)
    assert modifier_state(save) == after


def empty_square_spends_only_attacker(save):
    opposing_modifiers(save)
    result = spell_result(save, "guess", "attack", "2,4", 19, 1)
    assert roll_sides(result) == [20, 20] and not result["details"]["guess"]["hit"]
    assert consumed(result) == [("mocked", "mage", "worker"), ("mocked", "other", "worker")]
    assert len(modifier_state(save)[1]) == 1 and actor_view(save, "oak")["guiding_marked"]


def first_beam_spends_modifiers(save):
    opposing_modifiers(save)
    # The adjacent guard also imposes ranged disadvantage. Guiding Bolt
    # cancels all disadvantage on the first beam. The second takes the lower die.
    result = spell_result(save, "blast", "cast", "eldritch-blast oak", 1, 19, 2)
    assert roll_sides(result) == [20, 20, 20]
    assert [hit["natural"] for hit in result["details"]["spell_attacks"]["attacks"]] == [1, 2]
    assert len(consumed(result)) == 3
    owners = [edge for edge in result["details"]["event_ownership"]
              if edge["child"]["collection"] == "condition_events"]
    assert owners == [{"parent": {"collection": "spell_attack_targets", "index": 0},
                       "child": {"collection": "condition_events", "index": i}} for i in range(3)]


def cancelled_opportunity(save):
    opposing_modifiers(save, reaction=True)
    # The reacting guard is the attacker during the marked player's turn.
    before = modifier_state(save)
    assert "Missing a manual" in play(save, "leave", "step", "1,4", "--dice", "18", fail=True)
    assert modifier_state(save) == before
    result = spell_result(save, "leave", "step", "1,4", 1)
    assert "Oak Guard opportunity attack misses" in result["message"] and roll_sides(result) == [20]
    assert consumed(result) == [("mocked", "bard", "oak"), ("guiding-bolt", "mage", "worker")]
    after = modifier_state(save)
    assert not after[1] and not actor_view(save, "oak")["reaction_available"]
    assert spell_result(save, "leave", "step", "1,4", 1) == {**result, "replayed": True}
    assert modifier_state(save) == after


def check_modifiers(root, baseline):
    cases = (cancelled_attack, empty_square_spends_only_attacker, first_beam_spends_modifiers, cancelled_opportunity)
    for mode in ("classic", "default"):
        with patch.dict(os.environ):
            if mode == "classic":
                os.environ["TREEDALE_TURN_MODE"] = "classic"
            else:
                os.environ.pop("TREEDALE_TURN_MODE", None)
            tests = cases
            if baseline and mode == "classic":
                tests += (guiding_consumed_on_miss, guiding_cancels_disadvantage, guiding_opportunity_attack)
            for test in tests:
                save = root / f"{mode}-{test.__name__}.sqlite"
                test(save)
                if baseline:
                    prior = root / f"prior-{save.name}"
                    with patch.object(smoke, "BIN", baseline):
                        test(prior)
                    assert modifier_state(save) == modifier_state(prior), (mode, test.__name__)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-direct-save-riders-") as directory:
        root = Path(directory)
        acid_splash(root / "acid-splash.sqlite")
        npc_acid_splash(root / "npc-acid-splash.sqlite")
        acid_splash_determinism(root)
        mockery_expires(root / "mockery-expires.sqlite")
        mockery_spent_on_opportunity_attack(root / "mockery-opportunity.sqlite")
        check_modifiers(root, Path(sys.argv[2]).resolve() if len(sys.argv) == 3 else None)
    print("Acid Splash, Mockery, Guiding Bolt cancellation, expiry, rollback and reactions passed.")
