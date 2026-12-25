#!/usr/bin/env python3
"""Validate pilot rule definitions and emit data for the native executor."""

import argparse
import json
from pathlib import Path
import re


KINDS = {
    "attack-spell": {"spell-attack", "roll-pool", "damage"},
    "save-spell": {"saving-throw", "roll-pool", "damage"},
    "drink": {"roll-pool", "consume-item", "heal"},
    "healing-ability": {"roll-pool", "heal"},
    "healing-spell": {"roll-pool", "heal"},
    "area-spell": {"spend-spell-slot", "place-area"},
    "area-damage-spell": {"spend-spell-slot", "check-counterspell", "roll-pool", "select-area-targets",
                          "area-saving-throws", "resolve-area-damage"},
    "area-trigger-spell": {"select-area-targets", "area-saving-throws", "roll-pool", "resolve-area-damage"},
    "area-restraint-spell": {"select-area-targets", "area-saving-throws", "resolve-restraint"},
    "save-condition-spell": {"saving-throw", "apply-save-condition"},
    "area-condition-spell": {"select-area-targets", "area-saving-throws", "apply-save-condition"},
    "condition-lifecycle": set(),
    "area-item": {"consume-item", "place-area"},
    "area-exposure": {"dexterity-save", "apply-prone"},
}
# Availability of typed results, and the domains in which they are available.
OPTIONAL = {"area-trigger-spell": {"resolve-restraint"}}
OUTPUT = {"spell-attack": "hit", "dexterity-save": "failed-save", "saving-throw": "failed-save",
          "area-saving-throws": "failed-save"}
SAVE_CAST_STEPS = {
    "poison-spray": "check-counterspell",
    "sacred-flame": "check-counterspell",
    "vicious-mockery": "check-counterspell",
    "acid-splash": "check-counterspell",
}
ATTACK_CAST_STEPS = {
    "inflict-wounds": "spend-spell-slot",
    "guiding-bolt": "spend-spell-slot",
    "fire-bolt": "check-counterspell",
    "ray-of-frost": "check-counterspell",
    "shocking-grasp": "check-counterspell",
    "chill-touch": "check-counterspell",
}
PROP_ATTACKS = {"fire-bolt"}
# Lowest legal slots for the native zones that accept authored trigger pools.
TRIGGER_MIN_LEVEL = {"black-tentacles": 4, "insect-plague": 5}
TURN_CONDITIONS = {
    "frost-slowed": "TD_FROST_SLOWED",
    "shocked": "TD_SHOCKED",
    "healing-blocked": "TD_CHILL_TOUCH",
    "guiding-mark": "TD_GUIDING_MARK",
    "mocked": "TD_MOCKED",
}
ATTACK_PROGRAMS = {("attack-spell", slug) for slug in ATTACK_CAST_STEPS}
SAVE_PROGRAMS = {("save-spell", slug) for slug in SAVE_CAST_STEPS}
PILOT_PROGRAMS = ATTACK_PROGRAMS | SAVE_PROGRAMS | {
    ("healing-ability", "second-wind"),
    ("drink", "potion-of-healing"), ("drink", "potion-of-greater-healing"),
    ("drink", "potion-of-superior-healing"), ("drink", "potion-of-supreme-healing"),
    ("area-item", "slick-flask"), ("area-item", "trailmender-salve"),
    ("healing-spell", "cure-wounds"),
    ("area-spell", "grease"), ("area-exposure", "slick-v1"),
    ("area-damage-spell", "burning-hands"), ("area-damage-spell", "fireball"),
    ("area-damage-spell", "flame-strike"),
    ("area-trigger-spell", "moonbeam"), ("area-trigger-spell", "insect-plague"),
    ("area-trigger-spell", "black-tentacles"), ("area-restraint-spell", "web"),
    ("area-restraint-spell", "entangle"),
    ("save-condition-spell", "hold-person"), ("save-condition-spell", "hold-monster"),
    ("save-condition-spell", "phantasmal-killer"),
    ("area-condition-spell", "weird"),
    ("save-condition-spell", "flesh-to-stone"), ("save-condition-spell", "hideous-laughter"),
    ("condition-lifecycle", "contagion"),
}
SHIPPED_RULES = Path(__file__).resolve().parents[1] / "data/rule-pilot.json"
# Earlier version 1 documents may omit bindings migrated since the pilot.
MIGRATED_DEFAULTS = (ATTACK_PROGRAMS - {("attack-spell", "inflict-wounds")}) | SAVE_PROGRAMS | {
    ("healing-ability", "second-wind"),
    ("area-trigger-spell", "insect-plague"),
    ("area-trigger-spell", "black-tentacles"),
    ("area-restraint-spell", "web"),
    ("area-restraint-spell", "entangle"),
    ("save-condition-spell", "hold-person"), ("save-condition-spell", "hold-monster"),
    ("save-condition-spell", "phantasmal-killer"),
    ("area-condition-spell", "weird"), ("save-condition-spell", "flesh-to-stone"),
    ("save-condition-spell", "hideous-laughter"), ("condition-lifecycle", "contagion"),
}
SAVE_CONDITIONS = {"hold-person": "TD_PARALYZED", "hold-monster": "TD_MONSTER_PARALYZED",
                   "phantasmal-killer": "TD_PHANTASMAL_FEAR", "weird": "TD_WEIRD_FEAR",
                   "flesh-to-stone": "TD_STONE_RESTRAINT", "hideous-laughter": "TD_HIDEOUS_LAUGHTER",
                   "contagion": "TD_CONTAGION"}
SAVE_ABILITIES = {"strength": "TD_STR", "dexterity": "TD_DEX", "constitution": "TD_CON",
                  "intelligence": "TD_INT", "wisdom": "TD_WIS", "charisma": "TD_CHA"}
TARGET_POLICIES = {"active-humanoid": "TD_RULE_TARGET_ACTIVE_HUMANOID",
                   "active-creature": "TD_RULE_TARGET_ACTIVE_CREATURE",
                   "intelligence-over-4": "TD_RULE_TARGET_INTELLIGENCE_OVER_4"}
AREA_SHAPES = {"burst": "TD_BURST", "cone": "TD_CONE", "line": "TD_LINE", "cube": "TD_CUBE"}
DAMAGE_TYPES = {name: "TD_" + name.replace("-", "_").upper() for name in (
    "bludgeoning", "piercing", "force", "fire", "radiant", "lightning", "cold", "necrotic",
    "acid", "psychic", "thunder", "poison", "slashing",
)}
# A saved slick carries the existing native profile ID. Its already shipped
# exposure semantics are fixed for that ID, including across definition edits.
SLICK_V1 = [
    {"op": "dexterity-save"},
    {"op": "apply-prone", "when": "failed-save"},
]


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate key {key!r}")
        result[key] = value
    return result


def check(predicate, message):
    if not predicate:
        raise ValueError(message)


def integer(value, low, high):
    return type(value) is int and low <= value <= high


def enum(prefix, name):
    return prefix + name.replace("-", "_").upper()


def compile_document(document, migrated_defaults=()):
    check(isinstance(document, dict) and document.keys() == {"version", "definitions"}
          and integer(document["version"], 1, 1), "expected a version 1 rule document")
    definitions = document["definitions"]
    check(isinstance(definitions, list) and 1 <= len(definitions) <= 64,
          "expected 1 to 64 definitions")
    additions = [
        default for default in migrated_defaults
        if not any(isinstance(definition, dict)
                   and definition.get("id") == default["id"] and definition.get("kind") == default["kind"]
                   for definition in definitions)
    ]
    definitions = [*definitions, *additions]
    seen = set()
    drinks = set()
    rows = []
    for definition in definitions:
        check(isinstance(definition, dict), "expected a definition object")
        kind, slug = definition.get("kind"), definition.get("id")
        check(isinstance(kind, str) and kind in KINDS, f"unknown definition kind {kind!r}")
        check(isinstance(slug, str) and re.fullmatch(r"[a-z][a-z0-9-]{0,30}", slug),
              f"invalid definition ID {slug!r}")
        key = (kind, slug)
        check(key not in seen, f"duplicate definition {slug}")
        seen.add(key)
        fields = {"id", "kind", "steps"}
        item = None
        profile = "0"
        duration = dc = reach = count = sides = bonus = 0
        save_success_numerator = save_success_denominator = 0
        condition_kind = "TD_NO_CONDITION"
        condition_ability = "TD_STR"
        repeat_turn_end = False
        cleanup_on_save = False
        cleanup_on_source_end = False
        repeat_damage_on_failed_save = False
        condition_success_goal = 0
        condition_failure_goal = 0
        condition_failure_transition = "TD_RULE_TRANSITION_NONE"
        condition_transition_outcomes = 0
        disease_turn_effect = "TD_RULE_DISEASE_TURN_NONE"
        disease_damage_effect = "TD_RULE_DISEASE_DAMAGE_NONE"
        condition_melee_attack = False
        condition_attack_ability = "TD_STR"
        repeat_on_damage = False
        damage_save_advantage = False
        target_policy = "TD_RULE_TARGET_ACTIVE_CREATURE"
        roll_timing = "TD_RULE_ROLL_AFTER_SAVES"
        pool_scope = "TD_RULE_POOL_NONE"
        has_area_definition = False
        area_shape = "TD_BURST"
        area_reach = area_range = pool_base_level = pool_per_slot = 0
        second_count = second_sides = second_bonus = second_per_slot = 0
        second_damage_type, second_damage_name = "TD_BLUDGEONING", None
        required = KINDS[kind]
        cast_step = None
        if kind == "attack-spell":
            fields.add("pool_scope")
            check(definition.get("pool_scope") == "cast-shared", f"{slug}: direct attack pool must be cast-shared")
            pool_scope = "TD_RULE_POOL_CAST_SHARED"
            cast_step = ATTACK_CAST_STEPS.get(slug)
            check(cast_step is not None, f"{slug}: no native source adapter for {kind}")
            required = required | {cast_step}
        elif kind == "save-spell":
            fields.add("pool_scope")
            check(definition.get("pool_scope") == "cast-shared", f"{slug}: direct save pool must be cast-shared")
            pool_scope = "TD_RULE_POOL_CAST_SHARED"
            cast_step = SAVE_CAST_STEPS.get(slug)
            check(cast_step is not None, f"{slug}: no native source adapter for {kind}")
            required = required | {cast_step}
        elif kind == "area-spell":
            cast_step = "spend-spell-slot"
        elif kind == "area-damage-spell":
            fields.update(("roll_timing", "pool_scope", "save_success", "area", "pool"))
            roll_timing = definition.get("roll_timing")
            check(roll_timing == "before-saves", f"{slug}: unsupported area damage roll timing")
            roll_timing = "TD_RULE_ROLL_BEFORE_SAVES"
            check(definition.get("pool_scope") == "cast-shared", f"{slug}: area damage pool must be cast-shared")
            pool_scope = "TD_RULE_POOL_CAST_SHARED"
            area = definition.get("area")
            check(isinstance(area, dict) and area.keys() == {"shape", "reach_feet", "range_feet"}
                  and area.get("shape") in AREA_SHAPES
                  and integer(area.get("reach_feet"), 5, 300) and area["reach_feet"] % 5 == 0
                  and integer(area.get("range_feet"), 0, 300) and area["range_feet"] % 5 == 0,
                  f"{slug}: area needs a supported shape and bounded 5-foot dimensions")
            area_shape, area_reach, area_range = AREA_SHAPES[area["shape"]], area["reach_feet"] // 5, area["range_feet"] // 5
            pool = definition.get("pool")
            check(isinstance(pool, dict) and pool.keys() in (
                      {"base_level", "count", "sides", "per_slot"},
                      {"base_level", "count", "sides", "per_slot", "bonus"})
                  and integer(pool.get("base_level"), 1, 9) and integer(pool.get("count"), 1, 20)
                  and integer(pool.get("sides"), 2, 20) and integer(pool.get("per_slot"), 0, 10)
                  and integer(pool.get("bonus", 0), 0, 100)
                  and pool["count"] + (9 - pool["base_level"]) * pool["per_slot"] <= 64,
                  f"{slug}: pool needs bounded base level, count, sides, bonus, and per-slot scaling")
            pool_base_level, pool_per_slot = pool["base_level"], pool["per_slot"]
            count, sides, bonus = pool["count"], pool["sides"], pool.get("bonus", 0)
            if "second_pool" in definition:
                fields.add("second_pool")
                second = definition["second_pool"]
                check(isinstance(second, dict) and second.keys() in (
                          {"count", "sides", "per_slot"}, {"count", "sides", "per_slot", "bonus"})
                      and integer(second.get("count"), 1, 20) and integer(second.get("sides"), 2, 20)
                      and integer(second.get("per_slot"), 0, 10) and integer(second.get("bonus", 0), 0, 100)
                      and second["count"] + (9 - pool_base_level) * second["per_slot"] <= 64,
                      f"{slug}: second_pool needs bounded count, sides, bonus, and per-slot scaling")
                second_count, second_sides = second["count"], second["sides"]
                second_bonus, second_per_slot = second.get("bonus", 0), second["per_slot"]
                check(pool["count"] + second_count
                      + (9 - pool_base_level) * (pool_per_slot + second_per_slot) <= 64,
                      f"{slug}: combined damage pools exceed the 64-die cast limit")
            has_area_definition = True
            fraction = definition.get("save_success")
            check(isinstance(fraction, dict) and fraction.keys() == {"numerator", "denominator"}
                  and integer(fraction["numerator"], 0, 1) and integer(fraction["denominator"], 1, 2)
                  and (fraction["numerator"], fraction["denominator"]) in ((1, 1), (1, 2)),
                  f"{slug}: area save_success supports only full or half damage")
            save_success_numerator, save_success_denominator = fraction["numerator"], fraction["denominator"]
            if slug == "black-tentacles":
                required = required | {"resolve-restraint"}
        elif kind == "area-trigger-spell":
            fields.update(("roll_timing", "save_success", "pool_scope"))
            minimum = TRIGGER_MIN_LEVEL.get(slug)
            if minimum is None:
                check("pool" not in definition and "second_pool" not in definition,
                      f"{slug}: native trigger adapter does not support authored damage pools")
            check(definition.get("roll_timing") == "after-each-save", f"{slug}: unsupported trigger roll timing")
            roll_timing = "TD_RULE_ROLL_AFTER_SAVES"
            scope = definition.get("pool_scope")
            check(scope in ("per-target", "per-event"), f"{slug}: trigger pool must be per-target or per-event")
            pool_scope = "TD_RULE_POOL_PER_EVENT" if scope == "per-event" else "TD_RULE_POOL_PER_RECIPIENT"
            if "pool" in definition:
                fields.add("pool")
                pool = definition["pool"]
                check(isinstance(pool, dict) and pool.keys() in (
                          {"base_level", "count", "sides", "per_slot"},
                          {"base_level", "count", "sides", "per_slot", "bonus"})
                      and integer(pool.get("base_level"), 1, 9) and integer(pool.get("count"), 1, 20)
                      and integer(pool.get("sides"), 2, 20) and integer(pool.get("per_slot"), 0, 10)
                      and integer(pool.get("bonus", 0), 0, 100)
                      and pool["count"] + (9 - pool["base_level"]) * pool["per_slot"] <= 64,
                      f"{slug}: trigger pool needs bounded base level, count, sides, bonus, and scaling")
                pool_base_level, pool_per_slot = pool["base_level"], pool["per_slot"]
                count, sides, bonus = pool["count"], pool["sides"], pool.get("bonus", 0)
                # Scaling is nonnegative. Both groups share the base, but each
                # must still roll at least one die at the lowest legal slot.
                check(count + (minimum - pool_base_level) * pool_per_slot >= 1,
                      f"{slug}: trigger pool needs at least one die at slot {minimum}")
            if "second_pool" in definition:
                fields.update(("second_pool", "second_damage_type"))
                second = definition["second_pool"]
                damage_name = definition.get("second_damage_type")
                check(isinstance(second, dict) and second.keys() in (
                          {"count", "sides", "per_slot"}, {"count", "sides", "per_slot", "bonus"})
                      and integer(second.get("count"), 1, 20) and integer(second.get("sides"), 2, 20)
                      and integer(second.get("per_slot"), 0, 10) and integer(second.get("bonus", 0), 0, 100)
                      and isinstance(damage_name, str) and damage_name in DAMAGE_TYPES,
                      f"{slug}: second_pool needs bounded dice and a supported second_damage_type")
                check(count > 0, f"{slug}: second_pool requires a trigger pool")
                check(second["count"] + (minimum - pool_base_level) * second["per_slot"] >= 1,
                      f"{slug}: second_pool needs at least one die at slot {minimum}")
                check(count + second["count"]
                      + (9 - pool_base_level) * (pool_per_slot + second["per_slot"]) <= 64,
                      f"{slug}: combined trigger pools exceed the 64-die limit")
                second_count, second_sides = second["count"], second["sides"]
                second_bonus, second_per_slot = second.get("bonus", 0), second["per_slot"]
                second_damage_type, second_damage_name = DAMAGE_TYPES[damage_name], damage_name
            fraction = definition.get("save_success")
            check(isinstance(fraction, dict) and fraction.keys() == {"numerator", "denominator"}
                  and integer(fraction["numerator"], 0, 1) and integer(fraction["denominator"], 1, 2)
                  and (fraction["numerator"], fraction["denominator"]) in ((0, 1), (1, 1), (1, 2)),
                  f"{slug}: save_success supports only zero, half, or full damage")
            save_success_numerator, save_success_denominator = fraction["numerator"], fraction["denominator"]
        elif kind in ("save-condition-spell", "area-condition-spell", "condition-lifecycle"):
            fields.update(("condition", "save", "repeat", "targeting", "cleanup"))
            if kind == "condition-lifecycle":
                fields.add("duration")
                duration = definition.get("duration")
                check(integer(duration, 6, 604800) and duration % 6 == 0,
                      f"{slug}: lifecycle duration must be 6 to 604800 seconds in six-second increments")
            if slug in ("flesh-to-stone", "contagion"):
                fields.add("progression")
            if slug == "contagion":
                fields.update(("disease_effects", "initial_attack"))
            if slug in ("phantasmal-killer", "weird"):
                fields.add("repeat_damage")
            if slug == "hideous-laughter":
                fields.add("damage_trigger_save")
            check(definition.get("condition") == slug and slug in SAVE_CONDITIONS,
                  f"{slug}: unsupported save condition profile")
            check(definition.get("save") in SAVE_ABILITIES, f"{slug}: unsupported save ability")
            check(definition.get("repeat") == "target-turn-end", f"{slug}: expected target-turn-end repeat save")
            check(definition.get("targeting") in TARGET_POLICIES, f"{slug}: unsupported target eligibility")
            expected_cleanup = "on-save-or-expiry" if kind == "condition-lifecycle" else "on-save-or-source-end"
            check(definition.get("cleanup") == expected_cleanup,
                  f"{slug}: expected {expected_cleanup} cleanup policy")
            if slug in ("phantasmal-killer", "weird"):
                check(definition.get("repeat_damage") == "after-failed-save",
                      f"{slug}: repeat damage must follow a failed repeat save")
                repeat_damage_on_failed_save = True
            if slug in ("flesh-to-stone", "contagion"):
                progression = definition.get("progression")
                expected_progression = {"successes_to_end", "failures_to_transition", "failure_transition"}
                if slug == "contagion":
                    expected_progression.add("transition_outcomes")
                check(isinstance(progression, dict) and progression.keys() == expected_progression,
                      f"{slug}: progression has missing or unsupported thresholds, transition, or outcomes")
                condition_success_goal = progression["successes_to_end"]
                condition_failure_goal = progression["failures_to_transition"]
                check(integer(condition_success_goal, 1, 5) and integer(condition_failure_goal, 1, 5),
                      f"{slug}: progression thresholds must be from 1 to 5")
                transitions = {"petrified": "TD_RULE_TRANSITION_PETRIFY",
                               "disease-selection": "TD_RULE_TRANSITION_DISEASE_SELECTION"}
                condition_failure_transition = transitions.get(progression["failure_transition"],
                                                               "TD_RULE_TRANSITION_INVALID")
                check(condition_failure_transition != "TD_RULE_TRANSITION_INVALID",
                      f"{slug}: unsupported failure transition {progression['failure_transition']!r}")
                check((slug == "flesh-to-stone" and progression["failure_transition"] == "petrified")
                      or (slug == "contagion" and progression["failure_transition"] == "disease-selection"),
                      f"{slug}: transition is not supported by this condition profile")
                if slug == "contagion":
                    disease_outcomes = {"blinding-sickness": 1, "filth-fever": 2, "flesh-rot": 3,
                        "mindfire": 4, "seizure": 5, "slimy-doom": 6}
                    outcomes = progression["transition_outcomes"]
                    check(isinstance(outcomes, list) and len(outcomes) == len(disease_outcomes)
                          and len(set(outcomes)) == len(outcomes)
                          and set(outcomes) == set(disease_outcomes),
                          f"{slug}: transition_outcomes must enumerate all six distinct diseases")
                    for outcome in outcomes:
                        condition_transition_outcomes |= 1 << disease_outcomes[outcome]
                    effects = definition["disease_effects"]
                    check(isinstance(effects, dict) and effects.keys() == {"mindfire", "slimy-doom"},
                          f"{slug}: disease_effects must declare Mindfire and Slimy Doom")
                    check(isinstance(effects["mindfire"], dict)
                          and effects["mindfire"].keys() == {"turn_start"}
                          and effects["mindfire"]["turn_start"] == "confusion",
                          f"{slug}: Mindfire needs the Confusion turn-start behavior")
                    check(isinstance(effects["slimy-doom"], dict)
                          and effects["slimy-doom"].keys() == {"on_damage"}
                          and effects["slimy-doom"]["on_damage"] == "stun-until-next-turn",
                          f"{slug}: Slimy Doom needs the stun-on-damage behavior")
                    disease_turn_effect = "TD_RULE_DISEASE_TURN_CONFUSION"
                    disease_damage_effect = "TD_RULE_DISEASE_DAMAGE_STUN"
                    initial_attack = definition.get("initial_attack")
                    check(isinstance(initial_attack, dict) and initial_attack.keys() == {"reach", "ability"}
                          and initial_attack["reach"] == "melee"
                          and isinstance(initial_attack["ability"], str)
                          and initial_attack["ability"] in SAVE_ABILITIES,
                          f"{slug}: initial_attack must declare a melee reach and attack ability")
                    condition_melee_attack = True
                    condition_attack_ability = SAVE_ABILITIES[initial_attack["ability"]]
                    required = required | {"spell-attack", "apply-contagion"}
            if slug == "hideous-laughter":
                check(definition.get("damage_trigger_save") == "advantage",
                      f"{slug}: damage-triggered saves must have advantage")
                repeat_on_damage = damage_save_advantage = True
            condition_kind = SAVE_CONDITIONS[slug]
            condition_ability = SAVE_ABILITIES[definition["save"]]
            repeat_turn_end = True
            cleanup_on_save = True
            cleanup_on_source_end = definition["cleanup"] == "on-save-or-source-end"
            target_policy = TARGET_POLICIES[definition["targeting"]]
        if kind in ("drink", "area-item"):
            fields.add("item")
            item = definition.get("item")
            check(isinstance(item, str) and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 '()/-]{0,62}", item),
                  f"{slug}: invalid inventory identity")
            if kind == "drink":
                check(item.lower() not in drinks, f"{slug}: duplicate drink identity")
                drinks.add(item.lower())
        if kind in ("drink", "healing-ability"):
            fields.add("pool")
            pool = definition.get("pool")
            check(isinstance(pool, dict) and pool.keys() == {"count", "sides", "bonus"},
                  f"{slug}: pool needs count, sides, and bonus")
            count, sides, bonus = pool["count"], pool["sides"], pool["bonus"]
            check(integer(count, 1, 10) and integer(sides, 2, 20) and integer(bonus, 0, 40),
                  f"{slug}: expected pool count 1 to 10, sides 2 to 20, and bonus 0 to 40")
        if kind in ("area-spell", "area-item"):
            fields.update(("duration", "profile"))
            check(definition.get("profile") == "slick-v1", f"{slug}: unknown or unsupported area profile")
            profile = "TD_GREASE_AREA"
            duration = definition.get("duration")
            check(integer(duration, 6, 600) and duration % 6 == 0,
                  f"{slug}: duration must be 6 to 600 seconds in six-second increments")
        if kind == "area-item":
            fields.update(("dc", "range"))
            dc, reach = definition.get("dc"), definition.get("range")
            check(integer(dc, 1, 30) and integer(reach, 1, 12),
                  f"{slug}: expected DC 1 to 30 and range 1 to 12 squares")
            if "pool" in definition:
                fields.add("pool")
                pool = definition["pool"]
                check(isinstance(pool, dict) and pool.keys() == {"count", "sides", "bonus"},
                      f"{slug}: pool needs count, sides, and bonus")
                count, sides, bonus = pool["count"], pool["sides"], pool["bonus"]
                check(integer(count, 1, 10) and integer(sides, 2, 20) and integer(bonus, 0, 40),
                      f"{slug}: expected pool count 1 to 10, sides 2 to 20, and bonus 0 to 40")
                required = required | {"roll-pool", "heal"}
        check(definition.keys() == fields, f"{slug}: expected fields {', '.join(sorted(fields))}")
        # These adapters resolve existing spell/potion facts and one saved profile.
        if kind != "area-item":
            check(key in PILOT_PROGRAMS, f"{slug}: no native source adapter for {kind}")
        steps = definition["steps"]
        minimum_steps = 0 if kind == "condition-lifecycle" else 1
        check(isinstance(steps, list) and minimum_steps <= len(steps) <= 6,
              f"{slug}: expected {minimum_steps} to 6 steps")
        if kind == "area-exposure":
            check(steps == SLICK_V1, f"{slug}: saved exposure profile v1 is immutable")
        permitted = required | OPTIONAL.get(kind, set())
        if kind == "save-spell" or (kind == "attack-spell" and slug not in PROP_ATTACKS):
            permitted = required | {"apply-turn-condition"}
        outcome_guard = "failed-save" if kind == "save-spell" else "hit"
        if kind in ("area-damage-spell", "area-trigger-spell"):
            outcome_guard = "always"
        if kind in ("save-condition-spell", "area-condition-spell", "condition-lifecycle"):
            outcome_guard = "always"
        if kind == "condition-lifecycle" and slug == "contagion":
            outcome_guard = "hit"
        available = set()
        executed = {}
        operations = []
        for step in steps:
            check(isinstance(step, dict) and "op" in step, f"{slug}: malformed operation")
            op, guard = step["op"], step.get("when", "always")
            check(isinstance(op, str) and op in permitted and op not in executed,
                  f"{slug}: invalid or repeated operation {op!r}")
            step_fields = {"op", "when"} if "when" in step else {"op"}
            condition = "TD_NO_CONDITION"
            condition_id = "NULL"
            if op == "apply-turn-condition":
                step_fields.add("condition")
                name = step.get("condition")
                check(isinstance(name, str) and name in TURN_CONDITIONS, f"{slug}: unknown turn condition {name!r}")
                check("damage" in executed, f"{slug}: damage must come before {op}")
                condition, condition_id = TURN_CONDITIONS[name], json.dumps(name)
            if op == "apply-save-condition":
                prior_save = executed.get("area-saving-throws") if kind == "area-condition-spell" else executed.get("saving-throw")
                check(kind in ("save-condition-spell", "area-condition-spell") and prior_save == "always",
                      f"{slug}: condition application must follow its save")
            if op == "apply-contagion":
                check(kind == "condition-lifecycle" and slug == "contagion"
                      and executed.get("spell-attack") == "always",
                      f"{slug}: Contagion must apply only after its initial spell attack")
            check(step.keys() == step_fields, f"{slug}: malformed operation {op!r}")
            check(isinstance(guard, str) and (guard == "always" or guard in available),
                  f"{slug}: unavailable outcome {guard!r}")
            expected_guard = None
            if op in ("damage", "apply-turn-condition", "resolve-area-damage", "apply-contagion"):
                expected_guard = outcome_guard
            elif op == "apply-prone":
                expected_guard = "failed-save"
            if expected_guard:
                check(guard == expected_guard, f"{slug}: {op} requires {expected_guard}")
            elif op != "roll-pool":
                check(guard == "always", f"{slug}: {op} must be unconditional")
            if cast_step and op in ("spell-attack", "saving-throw", "place-area"):
                check(cast_step in executed, f"{slug}: {cast_step} must come before {op}")
            if op == "roll-pool" and kind in ("attack-spell", "save-spell"):
                origin = "saving-throw" if kind == "save-spell" else "spell-attack"
                check(origin in executed and guard == outcome_guard,
                      f"{slug}: damage dice must follow {origin} and require {outcome_guard}")
            if op in ("damage", "heal"):
                check(executed.get("roll-pool") == guard, f"{slug}: {op} needs an available roll pool")
            if op == "resolve-area-damage":
                check(kind in ("area-damage-spell", "area-trigger-spell"), f"{slug}: area damage resolution requires an area definition")
                check(executed.get("area-saving-throws") == "always" and "roll-pool" in executed,
                      f"{slug}: resolve target saves and damage before applying area damage")
                if kind == "area-damage-spell":
                    check(executed.get("roll-pool") == "always" and guard == "always",
                          f"{slug}: area damage resolution must follow its unconditional pool")
                else:
                    check(guard in ("always", executed.get("roll-pool")),
                          f"{slug}: area resolution must use its target's pool guard")
            if op == "resolve-restraint":
                if kind == "area-trigger-spell":
                    check(executed.get("resolve-area-damage") == "always",
                          f"{slug}: resolve restraint after area damage")
                else:
                    check(kind == "area-restraint-spell" and executed.get("area-saving-throws") == "always",
                          f"{slug}: resolve restraint after target saves")
                check(guard == "always", f"{slug}: restraint outcome must always resolve")
            if kind == "area-damage-spell" and op == "select-area-targets":
                check(executed.get("roll-pool") == "always", f"{slug}: roll damage before selecting area targets")
            if kind == "area-damage-spell" and op == "area-saving-throws":
                check(executed.get("select-area-targets") == "always", f"{slug}: select area targets before saves")
            if kind in ("area-trigger-spell", "area-restraint-spell", "area-condition-spell") and op == "area-saving-throws":
                check(executed.get("select-area-targets") == "always", f"{slug}: select exposed targets before saves")
            if kind == "area-trigger-spell" and op == "roll-pool":
                check(executed.get("area-saving-throws") == "always" and guard in ("always", "failed-save"),
                      f"{slug}: roll each target's pool after its save")
            if kind == "area-damage-spell" and op == "check-counterspell":
                check("spend-spell-slot" in executed, f"{slug}: spend the slot before Counterspell")
            if kind == "area-damage-spell" and op == "roll-pool":
                check("check-counterspell" in executed and guard == "always",
                      f"{slug}: area damage dice follow Counterspell")
            if (op == "heal" and kind in ("drink", "area-item")) or (op == "place-area" and kind == "area-item"):
                check("consume-item" in executed, f"{slug}: item cost must come before {op}")
            if op in OUTPUT:
                available.add(OUTPUT[op])
            executed[op] = guard
            operations.append(f"{{{enum('TD_RULE_', op)}, {enum('TD_RULE_IF_', guard)}, {condition}, {condition_id}}}")
        missing = required - executed.keys()
        check(not missing, f"{slug}: missing operations {', '.join(sorted(missing))}")
        if kind == "area-trigger-spell" and (save_success_numerator, save_success_denominator) == (0, 1):
            check(executed.get("roll-pool") == "failed-save",
                  f"{slug}: zero-on-success damage must roll only after a failed save")
        operation_initializers = ", ".join(operations) or "{0}"
        rows.append(
            f'    {{{enum("TD_RULE_", kind)}, "{slug}", {json.dumps(item) if item else "NULL"}, '
            f'{profile}, {duration}, {dc}, {reach}, {save_success_numerator}, {save_success_denominator}, '
            f'{roll_timing}, {pool_scope}, {{{count}, {sides}, {bonus}, {pool_per_slot}}}, '
            f'{{{second_count}, {second_sides}, {second_bonus}, {second_per_slot}}}, '
            f'{len(steps)}, {{{operation_initializers}}}, '
            f'{condition_kind}, {condition_ability}, {"true" if repeat_turn_end else "false"}, {target_policy}, '
            f'{"true" if cleanup_on_save else "false"}, {"true" if cleanup_on_source_end else "false"}, '
            f'{"true" if repeat_damage_on_failed_save else "false"}, '
            f'{condition_success_goal}, {condition_failure_goal}, '
            f'{condition_failure_transition}, '
            f'{condition_transition_outcomes}, '
            f'{disease_turn_effect}, {disease_damage_effect}, '
            f'{"true" if condition_melee_attack else "false"}, {condition_attack_ability}, '
            f'{"true" if repeat_on_damage else "false"}, {"true" if damage_save_advantage else "false"}, '
            f'{"true" if has_area_definition else "false"}, {area_shape}, {area_reach}, {area_range}, '
            f'{pool_base_level}, {pool_per_slot}, {second_damage_type}, '
            f'{json.dumps(second_damage_name) if second_damage_name else "NULL"}}},'
        )
    check(PILOT_PROGRAMS <= seen, "missing a shipped pilot binding")
    return "/* Generated from validated rule definitions. */\n" + "\n".join(rows) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path, nargs="?")
    args = parser.parse_args()
    try:
        document = json.loads(args.source.read_text(), object_pairs_hook=unique_object)
        defaults = ()
        if args.source.resolve() != SHIPPED_RULES:
            shipped = json.loads(SHIPPED_RULES.read_text(), object_pairs_hook=unique_object)
            defaults = [definition for definition in shipped["definitions"]
                        if (definition["kind"], definition["id"]) in MIGRATED_DEFAULTS]
        generated = compile_document(document, defaults)
        if args.output:
            args.output.write_text(generated)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{args.source}: {error}\n")


if __name__ == "__main__":
    main()
