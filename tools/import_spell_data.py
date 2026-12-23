"""Generate native spell rows from the bundled OGM SRD data."""

import json
from pathlib import Path
import re
import sys

slots_file, spells_file, facts_file, output_folder = map(Path, sys.argv[1:])
slots = json.loads(slots_file.read_text())["full"]
manifest = {spell["n"]: spell for spell in json.loads(spells_file.read_text())["spells"]}
facts = {}
for spell in json.loads(facts_file.read_text())["spells"]:
    for name in (spell["n"], *spell.get("a", [])):
        facts[name] = spell
output_folder.mkdir(parents=True, exist_ok=True)

rows = ["    {0},"] + [
    "    {" + ", ".join(map(str, slots[str(level)])) + "},"
    for level in range(1, 21)
]
(output_folder / "spell-slots.inc").write_text("/* OGM SRD 5.1 full-caster slot table. */\n" + "\n".join(rows) + "\n")

area_slugs = {level: [] for level in range(10)}

# The shape and range are from OGM's area-shape and spell rules.
areas = [
    ("Fireball", "TD_BURST", 20, 150),
    ("Burning Hands", "TD_CONE", 15, 0),
    ("Thunderwave", "TD_CUBE", 15, 0),
    ("Lightning Bolt", "TD_LINE", 100, 0),
    ("Cone of Cold", "TD_CONE", 60, 0),
    ("Ice Storm", "TD_BURST", 20, 300),
    ("Flame Strike", "TD_BURST", 10, 60),
    ("Circle of Death", "TD_BURST", 60, 150),
    ("Weird", "TD_BURST", 30, 120),
]
rows = ["/* OGM SRD 5.1 spell mechanics manifest. */"]
for name, shape, feet, distance in areas:
    spell = manifest[name]
    mechanics = spell["m"]
    assert mechanics["resolution"] == "save"
    condition = ""
    if name == "Weird":
        assert mechanics["condition"] == {"name": "frightened", "rounds": spell["u"]}
        assert mechanics["save"] == "wis" and mechanics["damageType"] == "psychic"
        assert not mechanics["halfOnSave"]
        condition = "    .condition = TD_WEIRD_FEAR,\n"
    else:
        assert mechanics["halfOnSave"]
    assert mechanics.get("areaFeet", feet) == feet
    push = "    .push = 2,\n" if name == "Thunderwave" else ""
    ground = "    .ground = TD_ICE_STORM_AREA,\n" if name == "Ice Storm" else ""
    slug = name.lower().replace(" ", "-")
    dice = {
        int(level): re.fullmatch(r"(\d+)d(\d+)(?:\+(\d+)d(\d+))?", value).groups()
        for level, value in spell["x"].items()
    }
    base = min(dice)
    sides = dice[base][1]
    assert all(dice[level][1] == sides for level in range(base, 10))
    counts = ", ".join(f"[{level - 1}] = {dice[level][0]}" for level in range(base, 10))
    second = ""
    if second_type := mechanics.get("secondType"):
        second_sides = dice[base][3]
        assert second_sides and all(dice[level][3] == second_sides for level in range(base, 10))
        second_counts = ", ".join(f"[{level - 1}] = {dice[level][2]}" for level in range(base, 10))
        second = (f'    .second_name = "{second_type}", .second_type = TD_{second_type.upper()},\n'
                  f'    .second_sides = {second_sides}, .second_dice = {{{second_counts}}},\n')
    else:
        assert all(row[2] is None for row in dice.values())
    area_slugs[base].append(slug)
    rows.append(
        f'static const TdAreaSpell {slug.replace("-", "_")} = {{\n'
        f'    .slug = "{slug}", .name = "{name}", .damage_name = "{mechanics["damageType"]}",\n'
        f'    .shape = {shape}, .type = TD_{mechanics["damageType"].upper()}, .save = TD_{mechanics["save"].upper()},\n'
        f'    .level = {base}, .sides = {sides}, .reach = {feet // 5}, .range = {distance // 5},\n'
        f'    .dice = {{{counts}}},\n'
        f'{condition}{push}{second}{ground}'
        '};'
    )
rows.append("static const TdAreaSpell *const area_spells[] = {"
            + ", ".join("&" + name.lower().replace(" ", "_") for name, *_ in areas) + "};")
(output_folder / "area-spells.inc").write_text("\n".join(rows) + "\n")

hold = manifest["Hold Person"]
assert hold["m"]["resolution"] == "save" and hold["m"]["save"] == "wis"
assert hold["m"]["condition"] == {"name": "paralyzed", "saveEnds": True}


def cantrip_scaling(spell):
    dice = [re.fullmatch(r"(\d+)d(\d+)", spell["x"][tier]).groups()
            for tier in ("c1", "c5", "c11", "c17")]
    sides = dice[0][1]
    assert all(die == sides for _, die in dice)
    return ", ".join(count for count, _ in dice), sides


# Each enabled row supplies the native casting ability, any existing rider,
# and any attack-count scaling from OGM's spell-mech-overrides.ts.
# Resolution, damage, scaling, and reach are imported from OGM.
direct_spells = [
    ("Ray of Frost", "TD_INT", None, None,
     "scaling cold spell attack and speed reduction until the caster's next turn", {}),
    ("Fire Bolt", "TD_INT", None, None,
     "scaling fire spell attack against creatures or damageable mapped objects", {"targets_props": True}),
    ("Sacred Flame", "TD_WIS", None, None,
     "scaling radiant damage against a visible creature on a failed Dexterity save, ignoring cover", {}),
    ("Eldritch Blast", "TD_CHA", None, None,
     "independently targeted force attacks with one to four beams by caster level",
     {"fixed_damage": "1d10", "caster_attacks": (1, 2, 3, 4)}),
    ("Guiding Bolt", "TD_WIS", None, None,
     "radiant spell attack and advantage on the next attack against the target", {}),
    ("Scorching Ray", "TD_INT", None, None,
     "three independently targeted fire attacks and one additional ray per higher slot level",
     {"slot_attacks": (3, 1)}),
    ("Poison Spray", "TD_INT", None, None,
     "scaling poison damage against a visible creature on a failed Constitution save", {}),
    ("Chill Touch", "TD_INT", None, None,
     "ranged necrotic cantrip that blocks healing until the caster's next turn", {}),
    ("Shocking Grasp", "TD_INT", None, None,
     "melee lightning cantrip that suppresses reactions until the target's next turn", {"leaves_turn_open": True}),
    ("Inflict Wounds", "TD_WIS", None, None,
     "touch-range necrotic spell attack with upcasting", {}),
    ("Acid Arrow", "TD_INT", "TD_ACID_ARROW",
     " The acid burns again at the end of the target's next turn.",
     "acid damage, half damage on a miss, and delayed damage on a hit",
     {"half_on_miss": True, "delayed_dice": (2, 1)}),
    ("Acid Splash", "TD_INT", None, None,
     "one creature or two adjacent creatures make independent Dexterity saves against acid",
     {"cluster_feet": 5}),
    ("Vicious Mockery", "TD_CHA", None, None,
     "psychic damage and one-use attack disadvantage on a failed Wisdom save", {}),
]
slugs = {level: [] for level in range(10)}
rows = ["/* Direct creature-targeting spells imported from OGM. */",
        "static const TdTargetSpell direct_spells[] = {"]
for name, ability, rider, note, support, overrides in direct_spells:
    assert overrides.keys() <= {
        "fixed_damage", "slot_attacks", "caster_attacks", "targets_props",
        "leaves_turn_open", "half_on_miss", "delayed_dice", "cluster_feet",
    }
    spell = manifest[name]
    rule = spell["m"]
    base = facts[name]["l"]
    distance = facts[name]["d"]
    if distance == "touch":
        assert rule.get("attack") == "melee"
        distance = 5
    assert distance > 0 and distance % 5 == 0
    slug = name.lower().replace(" ", "-")
    slugs[base].append(slug)
    if base:
        dice = {level: re.fullmatch(r"(\d+)d(\d+)", spell["x"][str(level)]).groups()
                for level in range(base, 10)}
        sides = dice[base][1]
        assert all(die == sides for _, die in dice.values())
        counts = ", ".join(f"[{level - 1}] = {count}" for level, (count, _) in dice.items())
        scaling = f".slot_dice = {{{counts}}}, .min_slot = {base}"
    else:
        if "fixed_damage" in overrides:
            assert not spell.get("x") and rule["resolution"] == "attack"
            count, sides = re.fullmatch(r"(\d+)d(\d+)", overrides["fixed_damage"]).groups()
            counts = ", ".join([count] * 4)
        else:
            counts, sides = cantrip_scaling(spell)
        scaling = f".scaling = {{{counts}}}"
    damage = rule["damageType"]
    rows.append(
        f'    {{.slug = "{slug}", .name = "{name}", .ability = {ability},\n'
        f'     .range = {distance // 5}, .damage = TD_{damage.upper()}, .damage_name = "{damage}",\n'
        f'     .sides = {sides}, {scaling}, .support = {json.dumps(support)},'
    )
    if rule["resolution"] == "save":
        assert rule.keys() <= {"resolution", "save", "damageType", "ignoresCover", "halfOnSave"}
        assert not rule["halfOnSave"]
        if cluster_feet := overrides.get("cluster_feet"):
            assert cluster_feet > 0 and cluster_feet % 5 == 0
            rows.append(f"     .cluster_range = {cluster_feet // 5},")
        save = rule["save"]
        cover = str(rule.get("ignoresCover", False)).lower()
        rows.append(f'     .save = TD_{save.upper()}, .save_name = "{save}", .ignores_cover = {cover},')
    else:
        assert rule.keys() == {"resolution", "attack", "damageType"}
        assert rule["resolution"] == "attack" and rule["attack"] in ("melee", "ranged")
        if rule["attack"] == "melee":
            rows.append("     .melee = true,")
    for flag in ("leaves_turn_open", "half_on_miss"):
        if overrides.get(flag):
            rows.append(f"     .{flag} = true,")
    if "delayed_dice" in overrides:
        initial, per_slot = overrides["delayed_dice"]
        assert base and rider and rule["resolution"] == "attack"
        assert int(sides) == 4  # The delayed acid rider rolls d4s.
        rows.append(f"     .base_delayed_dice = {initial}, .delayed_dice_per_slot = {per_slot},")
    if rider:
        rows.append(f'     .rider = {rider}, .rider_note = {json.dumps(note)},')
    if overrides.get("targets_props"):
        assert not base and rule["resolution"] == "attack" and not rider
        rows.append("     .targets_props = true,")
    if "slot_attacks" in overrides:
        count, per_slot = overrides["slot_attacks"]
        assert base and rule["resolution"] == "attack"
        rows.append(f"     .base_attacks = {count}, .attacks_per_slot = {per_slot},")
    if "caster_attacks" in overrides:
        attacks = overrides["caster_attacks"]
        assert not base and rule["resolution"] == "attack" and len(attacks) == 4 and min(attacks) > 0
        rows.append("     .tier_attacks = {" + ", ".join(map(str, attacks)) + "},")
    rows.append("    },")
rows.append("};")
(output_folder / "direct-spells.inc").write_text("\n".join(rows) + "\n")
(output_folder / "registered-spells.inc").write_text(
    "/* Generated spellbook prefixes by available slot level. */\n"
    + "".join(
        f'#define TD_REGISTERED_THROUGH_{level} '
        + json.dumps("".join(slug + ", " for tier in range(level + 1)
                              for slug in slugs[tier] + area_slugs[tier]
                              + (["hideous-laughter"] if tier == 1 else []))) + "\n"
        for level in range(1, 10)
    )
)

phantasmal = manifest["Phantasmal Killer"]
assert phantasmal["m"] == {
    "resolution": "save", "save": "wis", "halfOnSave": False, "damageType": "psychic",
    "condition": {"name": "frightened", "rounds": phantasmal["u"]},
}
phantasmal_counts = []
for level in range(4, 10):
    count, sides = re.fullmatch(r"(\d+)d(\d+)", phantasmal["x"][str(level)]).groups()
    assert sides == "10"
    phantasmal_counts.append(count)
stone = manifest["Flesh to Stone"]
assert stone["m"]["save"] == "con" and stone["m"]["condition"] == {"name": "restrained", "saveEnds": True}
(output_folder / "condition-spells.inc").write_text(
    "/* Timed spell data from the OGM SRD 5.1 spell manifest. */\n"
    f"enum {{ HOLD_PERSON_DURATION = {hold['u'] * 6}, PHANTASMAL_KILLER_DURATION = {phantasmal['u'] * 6}, "
    f"HOLD_MONSTER_DURATION = {manifest['Hold Monster']['u'] * 6}, "
    f"WEIRD_DURATION = {manifest['Weird']['u'] * 6}, FLESH_TO_STONE_DURATION = {stone['u'] * 6} }};\n"
    "static const int phantasmal_killer_dice[] = {" + ", ".join(phantasmal_counts) + "};\n"
)

# The OGM healing rules cap both mass spells at six targets. Mass Cure Wounds
# allows selected creatures in a 30-foot burst around its chosen point.
rows = ["/* OGM SRD 5.1 healing spells. */", "static const TdHealingSpell healing_spells[] = {"]
for name, targets, radius in (
    ("Cure Wounds", 1, 0),
    ("Healing Word", 1, 0),
    ("Mass Healing Word", 6, 0),
    ("Mass Cure Wounds", 6, 30),
):
    spell = manifest[name]
    facts_row = facts[name]
    base = facts_row["l"]
    reach = 1 if facts_row["d"] == "touch" else facts_row["d"] // 5
    assert spell["m"] == {"resolution": "heal"}
    rolls = {level: re.fullmatch(r"(\d+)d(\d+)", spell["x"][str(level)]).groups() for level in range(base, 10)}
    sides = rolls[base][1]
    assert all(roll[1] == sides for roll in rolls.values())
    dice = ", ".join(f"[{level - 1}] = {roll[0]}" for level, roll in rolls.items())
    bonus = str(facts_row.get("t") == "bonus").lower()
    rows.append(
        f'    {{.slug = "{name.lower().replace(" ", "-")}", .name = "{name}", .level = {base}, '
        f'.range = {reach}, .sides = {sides}, .bonus = {bonus}, .targets = {targets}, .radius = {radius // 5},\n'
        f'     .dice = {{{dice}}}}},'
    )
rows.append("};")
(output_folder / "healing-spells.inc").write_text("\n".join(rows) + "\n")

regenerate = manifest["Regenerate"]
assert regenerate["m"] == {"resolution": "heal"}
regenerate_roll = {regenerate["x"][str(level)] for level in range(7, 10)}
(count, sides), = [re.fullmatch(r"(\d+)d(\d+)", roll).groups() for roll in regenerate_roll]
(output_folder / "recurring-heals.inc").write_text(
    "/* Regenerate's dice and duration from OGM's SRD 5.1 spell manifest. */\n"
    f"enum {{ REGENERATE_DICE = {count}, REGENERATE_SIDES = {sides}, REGENERATE_DURATION = {regenerate['u'] * 6} }};\n"
)
