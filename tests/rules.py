"""Check the rule pilot through ordinary commands and a definition-only build."""

import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

import damage
from clouds import position
from conditions import actor_view
from hazards import add_mage, grease_alongside_moonbeam
from healing import spell_result
from inflict_wounds import inflict_wounds
from potions import grant, potions
import smoke
from scorching_ray import setup_targets
from spell_slots import look, start_caster
from tentacle_revision import check_tentacle_revision, edit_tentacles
from trigger_pools import check_trigger_pools
from willowbank import play


NATIVE = Path(__file__).resolve().parents[1]


def events(result):
    return [event["type"] for event in result["details"]["rule_events"]]


def attack(save, pilot=True, compare=True):
    start_caster(save, 3)
    add_mage(save, 4)
    before = look(save)
    assert "Missing a manual d10" in play(save, "rollback", "cast", "inflict-wounds mage",
                                        "--dice", "19", "2", fail=True)
    assert look(save) == before
    with sqlite3.connect(save) as db:
        assert not db.execute("SELECT 1 FROM game_event WHERE id='rollback'").fetchone()

    missed = spell_result(save, "rollback", "cast", "inflict-wounds mage", 1)
    assert "misses" in missed["message"]
    assert missed["details"]["spell_slot_deltas"][0] == -1
    attack_result = missed["details"]["spell_attack_result"]
    assert attack_result == {
        "spell": "inflict-wounds", "source": {"kind": "player", "id": "worker"},
        "target": {"kind": "npc", "id": "mage"}, "attack_mode": "melee", "ability": "wis",
        "natural": 1, "total": attack_result["total"], "target_ac": attack_result["target_ac"],
        "cover": 0, "hit": False, "critical": False, "damage": 0, "damage_type": "necrotic",
    }
    if pilot:
        assert events(missed) == ["spell-slot-spent", "attack"]
    replay = spell_result(save, "rollback", "cast", "inflict-wounds mage", 1)
    assert replay["replayed"] and replay["details"] == missed["details"]
    spell_result(save, "hold", "enemy-turn", "", 1)
    critical = spell_result(save, "critical", "cast", "inflict-wounds mage", 20, 1, 2, 3, 4, 5, 6)
    assert "critically hits Wizard for 21" in critical["message"]
    attack_result = critical["details"]["spell_attack_result"]
    assert attack_result["natural"] == 20 and attack_result["critical"] and attack_result["hit"]
    assert attack_result["damage"] == 21 and attack_result["damage_type"] == "necrotic"
    if pilot:
        assert events(critical) == ["spell-slot-spent", "attack", "damage"]
    if compare:
        repeat_save = save.with_name(save.stem + "-repeat.sqlite")
        repeated_miss, repeated_critical = attack(repeat_save, pilot, compare=False)
        assert missed["rolls"] == repeated_miss["rolls"] and missed["details"] == repeated_miss["details"]
        assert critical["rolls"] == repeated_critical["rolls"] and critical["details"] == repeated_critical["details"]
        def durable(save_path):
            with sqlite3.connect(save_path) as db:
                return (
                    db.execute("SELECT hp,slots_one FROM play_state WHERE id=1").fetchone(),
                    db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
                    db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                    db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
                )
        assert durable(save) == durable(repeat_save)
    return missed, critical


def slotless_counterspell(save):
    start_caster(save, 5)
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    assert "supported slot level" in play(save, "upcast", "cast", "fire-bolt@2 mage", fail=True)
    result = spell_result(save, "countered", "cast", "fire-bolt mage")
    assert events(result) == ["spell-countered"] and not result["rolls"]
    assert result["details"]["spell_slot_deltas"] == [0] * 9
    assert "Third-level slots 0" in smoke.run("npc", save, "mage")
    replayed = spell_result(save, "countered", "cast", "fire-bolt mage")
    assert replayed["replayed"] and replayed["details"] == result["details"]


def shocking_condition_receipt(save):
    start_caster(save, 5)
    add_mage(save, 4)
    hit = spell_result(save, "shock", "cast", "shocking-grasp mage", 19, 2, 2)
    assert events(hit) == ["attack", "damage", "condition-applied"]
    condition = hit["details"]["rule_events"][-1]
    assert condition["condition"] == "shocked" and condition["target"] == {"kind": "npc", "id": "mage"}
    assert actor_view(save, "worker")["current"] and actor_view(save, "worker")["action_spent"]
    assert not actor_view(save, "mage")["reaction_available"]
    replay = spell_result(save, "shock", "cast", "shocking-grasp mage", 19, 2, 2)
    assert replay["replayed"] and replay["details"] == hit["details"]
    assert actor_view(save, "mage")["shocked"]
    ended = spell_result(save, "finish", "end-turn", "")
    assert [event["type"] for event in ended["details"]["condition_events"]] == ["condition-expired"]
    assert actor_view(save, "mage")["reaction_available"]


def frost_hit_conditions(save):
    start_caster(save, 5)
    add_mage(save, 9)
    smoke.run("npc-defense", save, "mage", "cold", "immunity")

    miss = spell_result(save, "miss", "cast", "ray-of-frost mage", 1)
    assert events(miss) == ["attack"] and not actor_view(save, "mage")["frost_slowed"]
    spell_result(save, "hold", "enemy-turn", "")

    hit = spell_result(save, "slow", "cast", "ray-of-frost mage", 19, 2, 2)
    assert events(hit) == ["attack", "damage", "condition-applied"]
    assert hit["details"]["rule_events"][1]["amount"] == 0
    effect = hit["details"]["rule_events"][2]
    assert effect["condition"] == "frost-slowed"
    assert effect["source"] == {"kind": "player", "id": "worker"}
    assert effect["target"] == {"kind": "npc", "id": "mage"}
    assert actor_view(save, "mage")["movement_feet"] == 20
    replay = spell_result(save, "slow", "cast", "ray-of-frost mage", 19, 2, 2)
    assert replay["replayed"] and replay["details"] == hit["details"]

    expired = spell_result(save, "expiry", "enemy-turn", "")
    assert [effect["type"] for effect in expired["details"]["condition_events"]] == ["condition-expired"]
    assert not actor_view(save, "mage")["frost_slowed"]


def frost_on_defeat(save):
    start_caster(save, 5)
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "1", "0", "0")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 9, 4)
    result = spell_result(save, "defeat", "cast", "ray-of-frost mage", 19, 2, 2)
    assert events(result) == ["attack", "damage"]
    assert not result["details"]["condition_events"]


def chill_at_zero_hp(folder):
    for fatal in (False, True):
        save = folder / f"chill-at-zero-{fatal}.sqlite"
        start_caster(save, 5)
        add_mage(save, 9)
        with sqlite3.connect(save) as db:
            db.execute("UPDATE play_state SET hp=2 WHERE id=1")
        spell_result(save, "pass", "end-turn", "")
        faces = (19, 8, 8, 8, 8) if fatal else (19, 1, 1, 1, 1)
        hit = spell_result(save, "chill", "enemy-cast", "chill-touch", *faces)
        assert look(save)["hp"] == 0
        if fatal:
            assert events(hit) == ["attack", "damage"]
            assert not hit["details"]["condition_events"]
        else:
            assert events(hit) == ["attack", "damage", "condition-applied"]
            applied = hit["details"]["rule_events"][-1]
            assert applied["condition"] == "healing-blocked"
            assert applied["target"] == {"kind": "player", "id": "worker"}
            replay = spell_result(save, "chill", "enemy-cast", "chill-touch", *faces)
            assert replay["replayed"] and replay["details"] == hit["details"]
            assert actor_view(save, "worker")["healing_blocked"]


def guiding_mark_receipt(save):
    start_caster(save, 5)
    add_mage(save, 9)
    slots = look(save)["spell_slots"]
    faces = (19, 1, 2, 3, 4, 5)
    hit = spell_result(save, "mark", "cast", "guiding-bolt@2 mage", *faces)
    assert events(hit) == ["spell-slot-spent", "attack", "damage", "condition-applied"]
    spent, _, damage, mark = hit["details"]["rule_events"]
    assert spent["level"] == 2 and damage["amount"] == 15
    assert mark["condition"] == "guiding-mark" and mark["target"] == {"kind": "npc", "id": "mage"}
    assert actor_view(save, "mage")["guiding_marked"]
    replay = spell_result(save, "mark", "cast", "guiding-bolt@2 mage", *faces)
    assert replay["replayed"] and replay["details"] == hit["details"]
    assert look(save)["spell_slots"] == [slots[0], slots[1] - 1, *slots[2:]]


def poison_save_program(save):
    start_caster(save, 5)
    add_mage(save, 5)
    before = look(save)
    assert "Missing a manual d12" in play(
        save, "spray", "cast", "poison-spray mage", "--dice", "1", "7", fail=True
    )
    assert look(save) == before
    with sqlite3.connect(save) as db:
        assert not db.execute("SELECT 1 FROM game_event WHERE id='spray'").fetchone()
    failed = spell_result(save, "spray", "cast", "poison-spray mage", 1, 7, 8)
    assert events(failed) == ["saving-throw", "damage"]
    saving_throw, damage = failed["details"]["rule_events"]
    assert saving_throw["ability"] == "con" and saving_throw["total"] == 2 and not saving_throw["saved"]
    assert damage["amount"] == 15 and damage["damage_type"] == "poison"
    replay = spell_result(save, "spray", "cast", "poison-spray mage", 1, 7, 8)
    assert replay["replayed"] and replay["details"] == failed["details"]
    passed = spell_result(save, "npc-spray", "enemy-cast", "poison-spray", 20)
    assert events(passed) == ["saving-throw"] and [roll["sides"] for roll in passed["rolls"]] == [20]
    assert passed["details"]["spell_save"]["saved"] and passed["details"]["spell_save"]["damage"] == 0
    assert look(save)["spell_slots"] == before["spell_slots"]


def poison_spray_at_zero_hp(save):
    start_caster(save, 5)
    add_mage(save, 5)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=1 WHERE id=1")
    spell_result(save, "pass", "end-turn", "")
    spell_result(save, "downed", "enemy-cast", "poison-spray", 1, 1, 1, 1, 1)
    assert look(save)["hp"] == 0
    spell_result(save, "survive", "death-save", "", 10)
    result = spell_result(save, "spray", "enemy-cast", "poison-spray", 1, 1, 1, 1)
    assert events(result) == ["saving-throw", "damage"]
    assert [roll["sides"] for roll in result["rolls"]] == [12, 12, 12, 12]
    assert result["details"]["rule_events"][0]["total"] is None
    assert result["details"]["spell_save"]["total"] is None and result["details"]["spell_save"]["damage"] == 4


def countered_poison_spray(save):
    start_caster(save, 5)
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 5, 4)
    blocked = spell_result(save, "countered", "cast", "poison-spray mage")
    assert events(blocked) == ["spell-countered"] and not blocked["rolls"]
    assert blocked["details"]["spell_save"]["status"] == "countered"
    assert blocked["details"]["spell_save"]["countered_by"] == "mage"
    assert blocked["details"]["spell_save"]["candidates"] == [
        {"target": {"kind": "npc", "id": "mage"}, "decision": "selected", "result_index": None},
    ]
    assert blocked["details"]["spell_save"]["targets"] == []
    assert blocked["details"]["spell_slot_deltas"] == [0] * 9


def healing_receipt(save):
    start_caster(save, 3)
    grant(save, "grant", "Potion of Healing")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=4,caltrops_wound=1")
    healed = spell_result(save, "drink", "drink", "", 2, 3)
    assert events(healed) == ["item-consumed", "healing"]
    assert healed["details"]["healing"]["restored"] == 6
    assert not look(save)["caltrops_wound"]


def validation(folder):
    source = NATIVE / "data/rule-pilot.json"
    document = json.loads(source.read_text())
    item = next(rule for rule in document["definitions"] if rule["id"] == "slick-flask")
    item_fixture = json.loads((NATIVE / "fixtures/rule-pilot-item.json").read_text())
    assert {key: item[key] for key in item_fixture} == item_fixture
    validator = NATIVE / "tools/compile_rules.py"
    invalid = folder / "invalid.json"
    subprocess.run([sys.executable, validator, source], check=True)
    old = folder / "before-attack-migrations.json"
    old.write_text(json.dumps({**document, "definitions": [
        rule for rule in document["definitions"]
        if rule["kind"] not in ("attack-spell", "save-spell", "healing-ability") or rule["id"] == "inflict-wounds"
    ]}))
    compiled = folder / "compatible.inc"
    subprocess.run([sys.executable, validator, old, compiled], check=True)
    generated = compiled.read_text()
    assert '"fire-bolt"' in generated and "TD_RULE_CHECK_COUNTERSPELL" in generated
    assert '"ray-of-frost"' in generated and "TD_RULE_APPLY_TURN_CONDITION" in generated
    assert '"shocking-grasp"' in generated and "TD_SHOCKED" in generated
    assert '"chill-touch"' in generated and "TD_CHILL_TOUCH" in generated
    assert '"guiding-bolt"' in generated and "TD_GUIDING_MARK" in generated
    assert '"poison-spray"' in generated and "TD_RULE_SAVING_THROW" in generated
    assert '"sacred-flame"' in generated
    assert '"vicious-mockery"' in generated and "TD_MOCKED" in generated
    assert '"acid-splash"' in generated
    assert '"slick-flask"' in generated and "TD_RULE_AREA_ITEM" in generated
    assert '"cure-wounds"' in generated and "TD_RULE_HEALING_SPELL" in generated
    assert '"second-wind"' in generated and "TD_RULE_HEALING_ABILITY" in generated
    wind = next(rule for rule in document["definitions"] if rule["id"] == "second-wind")
    for mutation, message in (
        ({"steps": wind["steps"][::-1]}, "heal needs an available roll pool"),
        ({"pool": {"count":1, "sides":0, "bonus":0}}, "pool count 1 to 10"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            rule | mutation if rule == wind else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    drinks = [rule for rule in document["definitions"] if rule["kind"] == "drink"]
    assert {rule["id"] for rule in drinks} == {
        "potion-of-healing", "potion-of-greater-healing",
        "potion-of-superior-healing", "potion-of-supreme-healing",
    }
    for drink in drinks:
        for mutated, message in (
            ({key: value for key, value in drink.items() if key != "pool"}, "pool needs count, sides, and bonus"),
            ({**drink, "pool": {"count": 11, "sides": 4, "bonus": 2}}, "pool count 1 to 10"),
        ):
            invalid.write_text(json.dumps({**document, "definitions": [
                mutated if rule == drink else rule for rule in document["definitions"]
            ]}))
            result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
            assert result.returncode and message in result.stderr, result.stderr
    fireball = next(rule for rule in document["definitions"] if rule["id"] == "fireball")
    for mutated, message in (
        ({key: value for key, value in fireball.items() if key != "pool_scope"}, "must be cast-shared"),
        ({**fireball, "pool_scope": "per-target"}, "pool must be cast-shared"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule == fireball else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    flame_strike = next(rule for rule in document["definitions"] if rule["id"] == "flame-strike")
    for mutated, message in (
        ({**flame_strike, "second_pool": {"count": 4, "sides": 6}},
         "second_pool needs bounded count, sides, bonus, and per-slot scaling"),
        ({**flame_strike,
          "pool": {"base_level": 1, "count": 20, "sides": 6, "per_slot": 5},
          "second_pool": {"count": 10, "sides": 6, "per_slot": 1}},
         "combined damage pools exceed the 64-die cast limit"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule["id"] == "flame-strike" else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    moonbeam = next(rule for rule in document["definitions"] if rule["id"] == "moonbeam")
    tentacles = next(rule for rule in document["definitions"] if rule["id"] == "black-tentacles")
    insect_plague = next(rule for rule in document["definitions"] if rule["id"] == "insect-plague")
    for base, fraction in ((tentacles, {"numerator": 0, "denominator": 1}),
                           (moonbeam, {"numerator": 1, "denominator": 2}),
                           (moonbeam, {"numerator": 1, "denominator": 1})):
        valid = {**base, "save_success": fraction}
        valid_source = {**document, "definitions": [
            valid if rule == base else rule for rule in document["definitions"]
        ]}
        valid_path = folder / "valid-save-policy.json"
        valid_path.write_text(json.dumps(valid_source))
        subprocess.run([sys.executable, validator, valid_path, compiled], check=True)
        assert f', {fraction["numerator"]}, {fraction["denominator"]},' in compiled.read_text()
    always_roll = {**tentacles, "steps": [
        {**step, "when": "always"} if step["op"] == "roll-pool" else step
        for step in tentacles["steps"]
    ]}
    invalid_fraction = {**moonbeam, "save_success": {"numerator": 2, "denominator": 2}}
    zero_damage_area = {**fireball, "save_success": {"numerator": 0, "denominator": 1}}
    for mutated, message in (
        (invalid_fraction, "zero, half, or full"),
        (always_roll, "must roll only after a failed save"),
        (zero_damage_area, "only full or half"),
        ({**moonbeam, "pool": {"base_level": 2, "count": 1, "sides": 4, "per_slot": 0}},
         "native trigger adapter does not support authored damage pools"),
        ({**moonbeam, "second_pool": {"count": 1, "sides": 4, "per_slot": 0}},
         "native trigger adapter does not support authored damage pools"),
        ({**insect_plague, "pool": {"base_level": 5, "count": 20, "sides": 10, "per_slot": 12}},
         "trigger pool needs bounded base level"),
        ({**insect_plague, "pool": {"base_level": 1, "count": 20, "sides": 10, "per_slot": 10}},
         "trigger pool needs bounded base level"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule["id"] == mutated["id"] else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    cure_wounds = next(rule for rule in document["definitions"] if rule["id"] == "cure-wounds")
    for mutated, message in (
        ({**cure_wounds, "steps": [{"op": "heal"}, {"op": "roll-pool"}]}, "heal needs an available roll pool"),
        ({**cure_wounds, "steps": [{"op": "roll-pool"}]}, "missing operations"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule == cure_wounds else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    contagion = next(rule for rule in document["definitions"] if rule["id"] == "contagion")
    *attack_steps, apply_contagion = contagion["steps"]
    attack_error = "initial_attack must declare a melee reach and attack ability"
    rejected = folder / "rejected.inc"
    for mutated, message in (
        ({key: value for key, value in contagion.items() if key != "initial_attack"}, attack_error),
        ({**contagion, "initial_attack": {"reach": "melee", "ability": []}}, attack_error),
        ({**contagion, "steps": [{**apply_contagion, "when": "always"}, attack_steps[0]]},
         "Contagion must apply only after its initial spell attack"),
        ({**contagion, "steps": [attack_steps[0], {**apply_contagion, "when": "always"}]},
         "apply-contagion requires hit"),
        ({**contagion, "steps": attack_steps}, "missing operations apply-contagion"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule == contagion else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid, rejected], capture_output=True, text=True)
        assert result.returncode == 1 and not result.stdout, result
        assert result.stderr == f"{invalid}: contagion: {message}\n", result.stderr
        assert not rejected.exists()
    salve = next(rule for rule in document["definitions"] if rule["id"] == "trailmender-salve")
    salve_fixture = json.loads((NATIVE / "fixtures/trailmender-salve.json").read_text())
    assert salve == salve_fixture
    for mutated, message in (
        ({**item, "profile": "missing"}, "unsupported area profile"),
        ({**item, "duration": True}, "duration"),
        ({**item, "steps": [{"op": "place-area"}, {"op": "consume-item"}]}, "item cost"),
        ({**item, "steps": [{"op": "consume-item", "when": "hit"}, {"op": "place-area"}]}, "unavailable outcome"),
        ({**item, "steps": [{"op": "consume-item"}, {"op": "teleport"}]}, "invalid or repeated"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule == item else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    for mutated, message in (
        ({**salve, "pool": {"count": 11, "sides": 4, "bonus": 2}}, "pool count"),
        ({**salve, "steps": item["steps"]}, "missing operations"),
        ({**salve, "steps": [step for step in salve["steps"] if step["op"] != "roll-pool"]},
         "heal needs an available roll pool"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            mutated if rule == salve else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid],
                                capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr

    frost = next(rule for rule in document["definitions"] if rule["id"] == "ray-of-frost")
    *attack_steps, slowdown = frost["steps"]
    for steps, message in (
        ([*attack_steps, {**slowdown, "condition": "missing"}], "unknown turn condition"),
        ([*attack_steps, {**slowdown, "when": "always"}], "apply-turn-condition requires hit"),
        ([*attack_steps[:-1], slowdown, attack_steps[-1]], "damage must come before apply-turn-condition"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            {**rule, "steps": steps} if rule == frost else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr

    spray = next(rule for rule in document["definitions"] if rule["id"] == "poison-spray")
    counter, save, roll, damage = spray["steps"]
    for steps, message in (
        ([save, counter, roll, damage], "check-counterspell must come before saving-throw"),
        ([counter, roll, save, damage], "unavailable outcome"),
        ([counter, save, roll, {**damage, "when": "always"}], "damage requires failed-save"),
    ):
        invalid.write_text(json.dumps({**document, "definitions": [
            {**rule, "steps": steps} if rule == spray else rule for rule in document["definitions"]
        ]}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr

    mockery = next(rule for rule in document["definitions"] if rule["id"] == "vicious-mockery")
    *before_rider, rider = mockery["steps"]
    invalid.write_text(json.dumps({**document, "definitions": [
        {**rule, "steps": [*before_rider, {**rider, "when": "always"}]}
        if rule == mockery else rule for rule in document["definitions"]
    ]}))
    result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
    assert result.returncode and "apply-turn-condition requires failed-save" in result.stderr, result.stderr

    fire_bolt = next(rule for rule in document["definitions"] if rule["id"] == "fire-bolt")
    for definitions, message in (
        ([{**fire_bolt, "id": "unbound-spell"}], "no native source adapter for attack-spell"),
        ([{**fire_bolt, "steps": fire_bolt["steps"] * 3}], "expected 1 to 6 steps"),
        ([{**fire_bolt, "steps": [{"op": ["roll-pool"]}, *fire_bolt["steps"][1:]]}],
         "invalid or repeated operation"),
        ([{**fire_bolt, "extra_binding": "unbounded"}], "expected fields"),
        ([fire_bolt] * 65, "expected 1 to 64 definitions"),
    ):
        invalid.write_text(json.dumps({"version": document["version"], "definitions": definitions}))
        result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
        assert result.returncode and message in result.stderr, result.stderr
    bounded_area = next(rule for rule in document["definitions"] if rule["id"] == "fireball")
    invalid_area = {**bounded_area, "area": {**bounded_area["area"], "reach_feet": 305}}
    invalid.write_text(json.dumps({**document, "definitions": [
        invalid_area if rule["id"] == "fireball" else rule for rule in document["definitions"]
    ]}))
    result = subprocess.run([sys.executable, validator, invalid], capture_output=True, text=True)
    assert result.returncode and "area needs a supported shape and bounded 5-foot dimensions" in result.stderr, result.stderr


def compare_baseline(folder, baseline):
    original_binary = smoke.BIN
    originals = {}
    for pilot, binary in ((False, baseline), (True, original_binary)):
        legacy_run = smoke.run
        case_number = 0

        def compare(*args, fail=False):
            nonlocal case_number
            output = legacy_run(*args, fail=fail)
            if args[0] in {"play-json", "look-json", "npc", "inventory"}:
                comparable = output
                if args[0] in {"play-json", "look-json"} and not fail:
                    comparable = json.loads(output)
                    comparable.get("details", {}).pop("rule_events", None)
                if pilot:
                    assert comparable == originals[case_number], (args[0], case_number, comparable, originals[case_number])
                else:
                    originals[case_number] = comparable
                case_number += 1
            return output

        with (patch.object(smoke, "BIN", binary), patch("willowbank.run", compare),
              patch("healing.run", compare), patch("spell_slots.run", compare)):
            name = "new" if pilot else "old"
            attack(folder / f"{name}-strike.sqlite", pilot)
            inflict_wounds(folder / f"{name}-inflict.sqlite")
            potions(folder / f"{name}-potions.sqlite")
            grease_alongside_moonbeam(folder / f"{name}-grease.sqlite")
        assert case_number == len(originals)

    saved = folder / "active-before-pilot.sqlite"
    with patch.object(smoke, "BIN", baseline):
        start_caster(saved, 5)
        add_mage(saved, 9)
        original = spell_result(saved, "grease", "cast", "grease 10,4")
    assert "rule_events" not in original["details"]
    replay = spell_result(saved, "grease", "cast", "grease 10,4")
    assert replay["replayed"] and replay["details"] == original["details"]
    spell_result(saved, "hold", "enemy-turn", "")
    spell_result(saved, "approach", "step", "8,4")
    entered = spell_result(saved, "shove", "shove", "mage", 20, 1, 1)
    assert events(entered) == ["dexterity-save", "prone-applied"]


def prepare_item(save):
    start_caster(save, 5)
    grant(save, "item", "Slick Flask|2")
    add_mage(save, 9)
    assert "within 40 feet" in play(save, "far", "use-item", "slick-flask 13,4", fail=True)
    assert "used 1 of the 2 supplied dice" in play(
        save, "place", "use-item", "slick-flask 9,4", "--dice", "10", "10", fail=True
    )
    assert "2 x Slick Flask" in smoke.run("inventory", save) and not look(save)["hazard_cells"]
    assert not actor_view(save, "mage")["prone"]
    received = spell_result(save, "place", "use-item", "slick-flask 10,4")
    assert events(received) == ["item-consumed", "area-placed"]
    assert received["details"]["rule_events"][-1]["rule"] == "slick-flask"
    assert "1 x Slick Flask" in smoke.run("inventory", save)
    return received


def cross_slick(save, dc, falls):
    spell_result(save, "pass", "end-turn", "")
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "8,4")
    shoved = spell_result(save, "shove", "shove", "mage", 20, 1, 10)
    slipped, = shoved["details"]["hazard_events"]
    assert slipped["trigger"] == "entry" and slipped["dc"] == dc and slipped["fell"] == falls
    assert events(shoved) == (["dexterity-save", "prone-applied"] if falls else ["dexterity-save"])
    assert shoved["details"]["forced_moves"][0]["to"] == [10, 4]
    assert actor_view(save, "mage")["prone"] == falls


def item_weight_before_placement(save):
    start_caster(save, 5)
    grant(save, "heavy-item", "Slick Flask")
    play(save, "variant", "encumbrance", "on")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE inventory SET weight_lb=145 WHERE name='Slick Flask'")
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 19, 18, 1)
    position(save, "mage", 9, 4)
    assert actor_view(save, "worker")["movement_feet"] == 10
    result = spell_result(save, "spend", "use-item", "slick-flask 3,4", 1)
    assert result["rolls"] == [{"sides": 20, "face": 1}]
    assert events(result) == ["item-consumed", "area-placed", "dexterity-save", "prone-applied"]


def use_salve(save, repositioned_order=False):
    start_caster(save, 5)
    grant(save, "salve", "Trailmender Salve")
    add_mage(save, 5)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=1,caltrops_wound=1")
    before = look(save)
    action = "use-item"
    assert "within 15 feet" in play(save, "far", action, "trailmender-salve 7,4", fail=True)
    if not repositioned_order:
        # The missing placement save occurs after consuming and applying healing.
        assert "Missing a manual d20" in play(
            save, "salve-use", action, "trailmender-salve 5,4", "--dice", "2", "3", fail=True
        )
    assert look(save) == before and "Trailmender Salve" in smoke.run("inventory", save)
    with sqlite3.connect(save) as db:
        assert not db.execute("SELECT 1 FROM game_event WHERE id='salve-use'").fetchone()
    x = 5 if repositioned_order else 6
    aim = f"trailmender-salve {x},4"
    faces = (1, 2, 3) if repositioned_order else (2, 3)
    result = spell_result(save, "salve-use", action, aim, *faces)
    if repositioned_order:
        assert events(result) == ["item-consumed", "area-placed", "dexterity-save", "prone-applied", "healing"]
        assert result["message"].index("falls prone") < result["message"].index("You regain")
    else:
        assert events(result) == ["item-consumed", "healing", "area-placed"]
    healed = result["details"]["healing"]
    restored = 5 if repositioned_order else 7
    assert healed["item"] == "Trailmender Salve" and healed["target"] == "worker"
    assert healed["rolled_amount"] == healed["restored"] == restored and healed["remaining"] == 0
    typed = next(event for event in result["details"]["rule_events"] if event["type"] == "healing")
    assert typed["target"] == {"kind": "player", "id": "worker"}
    after = look(save)
    assert after["hp"] == 1 + restored and not after["caltrops_wound"]
    assert after["hazard_cells"] == [[x, 4], [x + 1, 4], [x, 5], [x + 1, 5]]
    assert actor_view(save, "worker")["action_spent"]
    assert "Trailmender Salve" not in smoke.run("inventory", save)
    replay = spell_result(save, "salve-use", action, aim, *faces)
    assert replay["replayed"] and replay["details"] == result["details"] and look(save) == after
    return result


def salve_entry_and_expiry(save):
    use_salve(save)
    spell_result(save, "pass", "end-turn", "")
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "4,4")
    shoved = spell_result(save, "shove", "shove", "mage", 20, 1, 1)
    slipped, = shoved["details"]["hazard_events"]
    assert slipped["trigger"] == "entry" and slipped["dc"] == 14 and slipped["fell"]
    position(save, "mage", 10, 4)
    for turn in (2, 3):
        spell_result(save, f"pass-{turn}", "end-turn", "")
        result = spell_result(save, f"hold-{turn}", "enemy-turn", "")
        if turn == 2:
            assert look(save)["hazard_cells"]
        else:
            assert events(result) == ["area-ended"] and not look(save)["hazard_cells"]


def salve_while_healing_blocked(save):
    start_caster(save, 5)
    grant(save, "salve", "Trailmender Salve")
    add_mage(save, 5)
    spell_result(save, "pass", "end-turn", "")
    spell_result(save, "chill", "enemy-cast", "chill-touch", 18, 1, 1, 1, 1)
    assert actor_view(save, "worker")["healing_blocked"]
    before = look(save)["hp"]
    result = spell_result(save, "blocked", "use-item", "trailmender-salve 6,4", 2, 3)
    assert events(result) == ["item-consumed", "healing", "area-placed"]
    assert result["details"]["healing"]["status"] == "blocked"
    assert look(save)["hp"] == before and look(save)["hazard_cells"]
    assert "Trailmender Salve" not in smoke.run("inventory", save)


def another_attack_applies_frost(save):
    start_caster(save, 3)
    add_mage(save, 4)
    hit = spell_result(save, "slow", "cast", "inflict-wounds mage", 19, 2, 4, 6)
    assert events(hit) == ["spell-slot-spent", "attack", "damage", "condition-applied"]
    condition = hit["details"]["rule_events"][-1]
    assert condition["rule"] == "inflict-wounds" and condition["condition"] == "frost-slowed"
    assert "Speed drops by 10 feet" in hit["message"] and actor_view(save, "mage")["movement_feet"] == 20
    ended = spell_result(save, "expiry", "enemy-turn", "", 1)
    assert [event["type"] for event in ended["details"]["condition_events"]] == ["condition-expired"]
    assert not actor_view(save, "mage")["frost_slowed"]


def direct_definition_replay(save):
    start_caster(save, 3)
    add_mage(save, 4)
    result = spell_result(save, "definition-stable", "cast", "inflict-wounds mage", 19, 2, 4, 6)
    assert result["details"]["rule_events"][-1]["condition"] == "frost-slowed"
    return result


def another_attack_applies_shock(save):
    start_caster(save, 3)
    smoke.run("npc-add", save, "scout", "Scout", "Willowbank", "guard")
    smoke.run("npc-goal", save, "scout", "hold")
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "scout,mage", 19, 10, 1)
    position(save, "scout", 9, 4)
    position(save, "mage", 4, 4)
    hit = spell_result(save, "shock", "cast", "inflict-wounds mage", 19, 2, 4, 6)
    assert events(hit) == ["spell-slot-spent", "attack", "damage", "condition-applied"]
    condition = hit["details"]["rule_events"][-1]
    assert condition["rule"] == "inflict-wounds" and condition["condition"] == "shocked"
    assert actor_view(save, "scout")["current"] and not actor_view(save, "mage")["reaction_available"]
    ended = spell_result(save, "scout-holds", "enemy-turn", "")
    assert [event["type"] for event in ended["details"]["condition_events"]] == ["condition-expired"]
    assert actor_view(save, "mage")["current"] and actor_view(save, "mage")["reaction_available"]


def full_save_policy(save):
    def cast(save_path):
        start_caster(save_path, 5)
        add_mage(save_path, 9)
        result = spell_result(save_path, "full-save-policy", "cast", "moonbeam 9,4", 20, 6, 7)
        _, saving_throw, rolled, damage_event = result["details"]["rule_events"]
        assert saving_throw["saved"] and rolled["amount"] == damage_event["rolled_damage"] == damage_event["amount"] == 13
        assert rolled["pool_groups"] == [
            {"damage_type": "radiant", "first_die": 1, "dice": 2, "sides": 10, "bonus": 0},
        ]
        replay = spell_result(save_path, "full-save-policy", "cast", "moonbeam 9,4", 20, 6, 7)
        assert replay["replayed"] and replay["details"] == result["details"]
        with sqlite3.connect(save_path) as db:
            assert db.execute("SELECT save_success_numerator,save_success_denominator FROM moonbeam").fetchone() == (1, 1)
            durable = (
                db.execute("SELECT hp,slots_two FROM play_state WHERE id=1").fetchone(),
                db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
                db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
            )
        return result, durable

    first, first_state = cast(save)
    second, second_state = cast(save.with_name(save.stem + "-repeat.sqlite"))
    assert first["rolls"] == second["rolls"] and first["details"] == second["details"]
    assert first_state == second_state


def second_pool_data_variant(save):
    start_caster(save, 11)
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 9, 4)
    result = spell_result(save, "two-groups", "cast", "flame-strike@6 9,4",
                          1, 2, 3, 4, 5, 1, 2, 3, 1)
    cast = result["details"]["area_cast"]
    assert cast["pool_groups"] == [
        {"damage_type": "fire", "first_die": 0, "dice": 5, "sides": 6, "bonus": 1},
        {"damage_type": "radiant", "first_die": 5, "dice": 3, "sides": 4, "bonus": 2},
    ]
    assert [roll["sides"] for roll in result["rolls"]] == [6] * 5 + [4] * 3 + [20]
    assert cast["damage_parts"] == [
        {"damage_type": "fire", "pool": 16}, {"damage_type": "radiant", "pool": 8},
    ]
    hit, = cast["targets"]
    assert not hit["saved"] and hit["damage"] == 24


def trigger_second_pool_data_variant(save):
    start_caster(save, 11)
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 19, 11)
    position(save, "mage", 9, 4)
    smoke.run("npc-defense", save, "mage", "fire", "resistance")
    result = spell_result(save, "two-trigger-groups", "cast", "insect-plague 11,4",
                          1, 1, 1, 1, 1, 2, 3)
    hit = next(event for event in result["details"]["rule_events"] if event["type"] == "damage")
    assert hit["damage_parts"] == [
        {"damage_type": "piercing", "pool": 4, "damage": 4},
        {"damage_type": "fire", "pool": 6, "damage": 3},
    ]
    assert [roll["sides"] for roll in result["rolls"][:7]] == [20, 10, 10, 10, 10, 4, 4]


def another_attack_blocks_healing(save):
    start_caster(save, 3)
    smoke.run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 4, 4)
    hit = spell_result(save, "block", "cast", "inflict-wounds mage", 19, 2, 4, 6)
    assert events(hit) == ["spell-slot-spent", "attack", "damage", "condition-applied"]
    condition = hit["details"]["rule_events"][-1]
    assert condition["rule"] == "inflict-wounds" and condition["condition"] == "healing-blocked"
    assert actor_view(save, "mage")["healing_blocked"]
    result = spell_result(save, "heal", "enemy-cast", "cure-wounds", 8)
    assert result["details"]["healing"]["status"] == "blocked"
    assert result["details"]["healing"]["restored"] == 0
    assert [event["type"] for event in result["details"]["condition_events"]] == ["condition-expired"]
    assert not actor_view(save, "mage")["healing_blocked"]


def another_attack_applies_guiding_mark(save):
    start_caster(save, 5)
    add_mage(save, 9)
    hit = spell_result(save, "mark", "cast", "ray-of-frost mage", 19, 2, 3)
    assert events(hit) == ["attack", "damage", "condition-applied"]
    condition = hit["details"]["rule_events"][-1]
    assert condition["rule"] == "ray-of-frost" and condition["condition"] == "guiding-mark"
    assert actor_view(save, "mage")["guiding_marked"] and not actor_view(save, "mage")["frost_slowed"]
    spell_result(save, "hold", "enemy-turn", "")
    beams = spell_result(save, "attack", "cast", "eldritch-blast mage", 1, 19, 10, 1)
    assert [roll["sides"] for roll in beams["rolls"]] == [20, 20, 10, 20]
    first, second = beams["details"]["spell_attacks"]["attacks"]
    assert first["hit"] and not second["hit"]
    used, = beams["details"]["condition_events"]
    assert used["type"] == "condition-consumed" and used["condition"] == "guiding-bolt"
    assert not actor_view(save, "mage")["guiding_marked"]


def another_failed_save_mocks(save):
    start_caster(save, 5)
    add_mage(save, 4)
    result = spell_result(save, "mock", "cast", "sacred-flame mage", 1, 2, 3)
    assert events(result) == ["saving-throw", "damage", "condition-applied"]
    condition = result["details"]["rule_events"][-1]
    assert condition["condition"] == "mocked" and condition["rule"] == "sacred-flame"
    assert result["details"]["condition_events"][0]["total"] == result["details"]["spell_save"]["total"]

    attack = spell_result(save, "attack", "enemy-melee", "", 19, 1)
    assert [roll["sides"] for roll in attack["rolls"]] == [20, 20] and "misses" in attack["message"]
    consumed, = attack["details"]["condition_events"]
    assert consumed["type"] == "condition-consumed" and consumed["condition"] == "mocked"


def clustered_save_applies_one_condition(save):
    start_caster(save, 5)
    setup_targets(save, ["oak", "pine"])
    result = spell_result(save, "splash", "cast", "acid-splash oak,pine", 20, 1, 2, 3)
    assert events(result) == ["saving-throw", "saving-throw", "damage", "condition-applied"]
    event = result["details"]["rule_events"][-1]
    assert event["rule"] == "acid-splash" and event["condition"] == "frost-slowed"
    assert event["target"] == {"kind": "npc", "id": "pine"}
    assert not actor_view(save, "oak")["frost_slowed"] and actor_view(save, "pine")["frost_slowed"]


def definition_only(folder):
    source = folder / "content.json"
    build = folder / "build"
    document = json.loads((NATIVE / "data/rule-pilot.json").read_text())
    item = next(rule for rule in document["definitions"] if rule["id"] == "slick-flask")
    salve = next(rule for rule in document["definitions"] if rule["id"] == "trailmender-salve")
    inflict = next(rule for rule in document["definitions"] if rule["id"] == "inflict-wounds")
    fireball = next(rule for rule in document["definitions"] if rule["id"] == "fireball")
    flame_strike = next(rule for rule in document["definitions"] if rule["id"] == "flame-strike")
    moonbeam = next(rule for rule in document["definitions"] if rule["id"] == "moonbeam")
    insect_plague = next(rule for rule in document["definitions"] if rule["id"] == "insect-plague")

    # A legal Moonbeam edit changes the guard for new casts. An already saved
    # area must continue using the guard captured by its original cast.
    moonbeam_source = json.loads((NATIVE / "data/rule-pilot.json").read_text())
    moonbeam_rule = next(rule for rule in moonbeam_source["definitions"] if rule["id"] == "moonbeam")
    moonbeam_rule["save_success"] = {"numerator": 0, "denominator": 1}
    for step in moonbeam_rule["steps"]:
        if step["op"] == "roll-pool":
            step["when"] = "failed-save"
    moonbeam_content = folder / "moonbeam-zero-content.json"
    moonbeam_content.write_text(json.dumps(moonbeam_source))
    moonbeam_build = folder / "moonbeam-zero-build"
    subprocess.run(["make", "-s", "-j4", "-C", NATIVE, f"BUILD={moonbeam_build}",
                    f"RULE_DEFINITIONS={moonbeam_content}"], check=True)
    default_binary = smoke.BIN
    active = folder / "moonbeam-active-before-edit.sqlite"
    with patch.object(smoke, "BIN", default_binary):
        start_caster(active, 5)
        add_mage(active, 9)
        spell_result(active, "moonbeam-cast", "cast", "moonbeam 9,4", 20, 6, 7)
        spell_result(active, "mage-turn", "enemy-turn", "")
        with sqlite3.connect(active) as db:
            db.execute("UPDATE encounter_fighter SET x=8,y=6 WHERE seat=0")
            assert db.execute("SELECT roll_pool_guard FROM moonbeam").fetchone() == (0,)

    with patch.object(smoke, "BIN", moonbeam_build / "treedale"):
        old_area = spell_result(active, "old-moonbeam-entry", "step", "8,5", 20, 6, 7, 20)
        assert all(e["origin_cast_id"] == "moonbeam-cast" for e in old_area["details"]["rule_events"])
        assert [roll["sides"] for roll in old_area["rolls"]] == [20, 10, 10, 20], old_area["rolls"]
        assert old_area["details"]["hp_delta"] == -6 and old_area["details"]["spell_slot_deltas"] == [0] * 9
        replay = spell_result(active, "old-moonbeam-entry", "step", "8,5", 20, 6, 7, 20)
        assert replay["replayed"] and replay["details"] == old_area["details"]

        new_area = folder / "moonbeam-new-cast.sqlite"
        start_caster(new_area, 5)
        add_mage(new_area, 9)
        spell_result(new_area, "new-moonbeam-cast", "cast", "moonbeam 9,4", 20)
        spell_result(new_area, "new-mage-turn", "enemy-turn", "")
        with sqlite3.connect(new_area) as db:
            db.execute("UPDATE encounter_fighter SET x=8,y=6 WHERE seat=0")
            assert db.execute("SELECT save_success_numerator,save_success_denominator,roll_pool_guard FROM moonbeam") \
                .fetchone() == (0, 1, 2)
        new_entry = spell_result(new_area, "new-moonbeam-entry", "step", "8,5", 20)
        assert new_entry["details"]["rule_events"][-1]["origin_cast_id"] == "new-moonbeam-cast"
        assert [roll["sides"] for roll in new_entry["rolls"]] == [20], new_entry["rolls"]
        assert new_entry["details"]["hp_delta"] == 0
    fireball["area"] = {"shape": "cone", "reach_feet": 15, "range_feet": 0}
    fireball["pool"] = {"base_level": 3, "count": 2, "sides": 6, "per_slot": 0}
    moonbeam["save_success"] = {"numerator": 1, "denominator": 1}
    flame_strike["pool"]["bonus"] = 1
    flame_strike["second_pool"] = {"count": 3, "sides": 4, "per_slot": 0, "bonus": 2}
    insect_plague["second_pool"] = {"count": 2, "sides": 4, "per_slot": 0, "bonus": 1}
    insect_plague["second_damage_type"] = "fire"
    edit_tentacles(document)
    area_saved = folder / "fireball-data-only.sqlite"
    # Change just the ability's compiled pool. The Fighter level still adds 2.
    wind = next(rule for rule in document["definitions"] if rule["id"] == "second-wind")
    wind["pool"] = {"count": 2, "sides": 4, "bonus": 1}
    direct_saved = folder / "inflict-wounds-data-only.sqlite"
    active_area_saved = folder / "active-area-definition-edit.sqlite"
    inflict["steps"].append({"op": "apply-turn-condition", "when": "hit", "condition": "frost-slowed"})

    def rebuild():
        source.write_text(json.dumps(document))
        subprocess.run(["make", "-s", "-j4", "-C", NATIVE, f"BUILD={build}", f"RULE_DEFINITIONS={source}"], check=True)

    rebuild()
    check_tentacle_revision(folder, build / "treedale")

    default_bin = smoke.BIN
    smoke.BIN = build / "treedale"
    fighter = folder / "wind-data-only.sqlite"
    smoke.run("init", fighter, smoke.BUNDLE)
    smoke.run("actor-add", fighter, "river", "River", "2", "16", "14", "14", "10", "12", "8")
    smoke.run("play", fighter, "begin", "river", "start", "fighter athletics history")
    custom = json.loads(smoke.run("play-json", fighter, "wind", "river", "second-wind", "--dice", "3", "4"))
    assert custom["details"]["healing"]["rolled_amount"] == 10
    with patch.object(smoke, "BIN", default_bin):
        replay = json.loads(smoke.run("play-json", fighter, "wind", "river", "second-wind", "--dice", "3", "4"))
        assert replay["replayed"] and replay["details"] == custom["details"]
        assert json.loads(smoke.run("look-json", fighter))["character"]["second_wind"] == 0
    start_caster(active_area_saved, 11)
    smoke.run("npc-add", active_area_saved, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    smoke.run("npc-goal", active_area_saved, "mage", "hold")
    spell_result(active_area_saved, "fight-area", "fight", "mage", 19, 11)
    position(active_area_saved, "mage", 9, 4)
    spell_result(active_area_saved, "plague-area", "cast", "insect-plague 11,4", 1, 1, 2, 3, 4, 1, 2)
    with sqlite3.connect(active_area_saved) as db:
        pinned = db.execute("SELECT rule_snapshot_version,rule_save_numerator,rule_save_denominator,"
                            "rule_step_count,rule_pool_base_level,rule_pool_count,rule_pool_sides,"
                            "rule_pool_per_slot,rule_second_pool_count,rule_second_pool_sides,"
                            "rule_second_pool_bonus,rule_second_pool_per_slot,rule_second_damage_type "
                            "FROM encounter_cloud WHERE kind=24").fetchone()
    assert pinned == (3, 1, 2, 4, 5, 4, 10, 1, 2, 4, 1, 0, 3), pinned
    smoke.BIN = default_bin

    with patch.object(smoke, "BIN", build / "treedale"):
        full_save_policy(folder / "full-save-policy.sqlite")
        second_pool_data_variant(folder / "second-pool.sqlite")
        trigger_second_pool_data_variant(folder / "trigger-second-pool.sqlite")
        area_original = damage.definition_only_variant(area_saved)
        direct_original = direct_definition_replay(direct_saved)
        another_attack_applies_frost(folder / "frost-wounds.sqlite")
        item_weight_before_placement(folder / "weight.sqlite")
        salve_entry_and_expiry(folder / "salve.sqlite")
        salve_while_healing_blocked(folder / "blocked-salve.sqlite")
        saved = folder / "first.sqlite"
        received = prepare_item(saved)
        initial = received["details"]["rule_events"][-1]
        assert initial["dc"] == 30

        item.update(dc=1, duration=12)
        fireball["area"] = {"shape": "burst", "reach_feet": 20, "range_feet": 150}
        fireball["pool"] = {"base_level": 3, "count": 8, "sides": 6, "per_slot": 1}
        salve["pool"]["bonus"] = 0
        roll, consume, heal, place = salve["steps"]
        salve["steps"] = [consume, place, roll, heal]
        inflict["steps"][-1]["condition"] = "shocked"
        rebuild()
        replayed_area = json.loads(smoke.run("play-json", area_saved, "variant", "worker", "cast",
                                             "fireball 4,4", "--dice", "1", "1"))
        assert replayed_area["replayed"] and replayed_area["details"] == area_original
        replayed_direct = json.loads(smoke.run("play-json", direct_saved, "definition-stable", "worker",
                                               "cast", "inflict-wounds mage", "--dice", "19", "2", "4", "6"))
        assert replayed_direct["replayed"] and replayed_direct["details"] == direct_original["details"]
        another_attack_applies_shock(folder / "shock-wounds.sqlite")
        use_salve(folder / "salve-adjusted.sqlite", repositioned_order=True)
        replayed = spell_result(saved, "place", "use-item", "slick-flask 10,4")
        assert replayed["replayed"] and replayed["details"] == received["details"]
        assert "1 x Slick Flask" in smoke.run("inventory", saved)
        assert look(saved)["hazard_cells"] == look(saved)["difficult_cells"]
        cross_slick(saved, 30, True)

        adjusted = folder / "second.sqlite"
        received = prepare_item(adjusted)
        changed = received["details"]["rule_events"][-1]
        assert changed["dc"] == 1 and changed["expires"] == initial["expires"] - 48
        cross_slick(adjusted, 1, False)

        for save, expiry in ((saved, initial["expires"]), (adjusted, changed["expires"])):
            position(save, "mage", 13, 4)
            spell_result(save, "end", "end-turn", "")
            with sqlite3.connect(save) as db:
                assert db.execute("SELECT expires FROM encounter_hazard").fetchone() == (expiry,)
                db.execute("UPDATE play_state SET seconds=?", (expiry - 6,))
            result = spell_result(save, "expires", "enemy-turn", "")
            expired, = result["details"]["hazard_events"]
            assert expired["type"] == "expired" and not look(save)["hazard_cells"]
            assert events(result) == ["area-ended"] and result["details"]["rule_events"][0]["reason"] == "expired"

        moonbeam["save_success"] = {"numerator": 1, "denominator": 2}
        insect_plague["save_success"] = {"numerator": 1, "denominator": 1}
        insect_plague["pool"]["count"] = 1
        insect_plague["pool"]["per_slot"] = 0
        inflict["steps"][-1]["condition"] = "healing-blocked"
        ray = next(rule for rule in document["definitions"] if rule["id"] == "ray-of-frost")
        ray["steps"][-1]["condition"] = "guiding-mark"
        flame = next(rule for rule in document["definitions"] if rule["id"] == "sacred-flame")
        flame["steps"].append({"op": "apply-turn-condition", "when": "failed-save", "condition": "mocked"})
        acid = next(rule for rule in document["definitions"] if rule["id"] == "acid-splash")
        acid["steps"].append({"op": "apply-turn-condition", "when": "failed-save", "condition": "frost-slowed"})
        rebuild()
        edited_active = spell_result(active_area_saved, "edited-trigger", "enemy-turn", "", 20, 1, 1, 1, 1, 1, 1)
        old_damage, = edited_active["details"]["hazard_events"]
        assert old_damage["origin_cast_id"] == "plague-area"
        assert all(e["origin_cast_id"] == "plague-area" for e in edited_active["details"]["rule_events"])
        replay = spell_result(active_area_saved, "edited-trigger", "enemy-turn", "", 20, 1, 1, 1, 1, 1, 1)
        assert replay == {**edited_active, "replayed": True}
        assert old_damage["saved"] and old_damage["rolled_damage"] == 4 and old_damage["damage"] == 3, old_damage
        another_attack_blocks_healing(folder / "chill-wounds.sqlite")
        another_attack_applies_guiding_mark(folder / "guided-ray.sqlite")
        another_failed_save_mocks(folder / "mocking-flame.sqlite")
        clustered_save_applies_one_condition(folder / "frost-splash.sqlite")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-rules-") as directory:
        folder = Path(directory)
        if "--content" in sys.argv:
            definition_only(folder)
        elif "--baseline" in sys.argv:
            compare_baseline(folder, Path(sys.argv[-1]).resolve())
        else:
            validation(folder)
            check_trigger_pools(folder)
            attack(folder / "attack.sqlite")
            slotless_counterspell(folder / "counterspell.sqlite")
            shocking_condition_receipt(folder / "shock.sqlite")
            frost_hit_conditions(folder / "frost-hit.sqlite")
            frost_on_defeat(folder / "frost-defeat.sqlite")
            chill_at_zero_hp(folder)
            guiding_mark_receipt(folder / "guiding.sqlite")
            poison_save_program(folder / "poison-save.sqlite")
            poison_spray_at_zero_hp(folder / "poison-zero.sqlite")
            countered_poison_spray(folder / "poison-counter.sqlite")
            healing_receipt(folder / "heal.sqlite")
            item_save = folder / "shipped-slick-flask.sqlite"
            prepare_item(item_save)
            cross_slick(item_save, 30, True)
            use_salve(folder / "shipped-salve.sqlite")
            salve_while_healing_blocked(folder / "blocked-salve.sqlite")
            salve_entry_and_expiry(folder / "salve-entry.sqlite")
    print("Rule language checks passed.")
