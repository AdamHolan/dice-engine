"""Check one Weird casting across multiple targets, turns, and save reloads."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from phantasmal_killer import psychic
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def player_casts(save):
    start_caster(save, 17)
    assert "weird" in look(save)["prepared_spells"]
    for name in ("first", "second", "steady", "lasting", "outside"):
        run("npc-add", save, name, name.capitalize(), "Willowbank", "guard")
    run("npc-goal", save, "lasting", "hold")
    run("npc-defense", save, "second", "psychic", "resistance")
    spell_result(save, "fight", "fight", "first,second,steady,lasting,outside", 20, 17, 14, 11, 8, 5)
    with sqlite3.connect(save) as db:
        db.executemany("UPDATE encounter_fighter SET x=?,y=? WHERE npc_id=?",
                       [(4, 4, "first"), (4, 5, "second"), (4, 3, "steady"),
                        (5, 4, "lasting"), (2, 4, "outside")])
        db.execute("UPDATE npc_combatant SET hp=40,max_hp=40 WHERE id='second'")
    assert "Missing a manual d20" in play(save, "cast", "cast", "weird 10,4", "--dice", "1", "1", "20", fail=True)
    assert look(save)["spell_slots"][8] == 1 and not look(save)["concentration"]

    initial = spell_result(save, "cast", "cast", "weird 10,4", 1, 1, 20, 1)["details"]
    assert initial["spell_slot_deltas"][8] == -1 and initial["delayed_damage"] == []
    cast = initial["area_cast"]
    assert cast["save_ability"] == "wis" and cast["damage_pool"] == 0
    assert [(hit["id"], hit["saved"], hit["damage"]) for hit in cast["targets"]] == [
        ("first", False, 0), ("second", False, 0), ("steady", True, 0), ("lasting", False, 0),
    ]
    rule_events = initial["rule_events"]
    assert [event["type"] for event in rule_events] == [
        "area-targets-selected",
        "saving-throw", "save-condition-resolved",
        "saving-throw", "save-condition-resolved",
        "saving-throw", "save-condition-resolved",
        "saving-throw", "save-condition-resolved",
    ]
    assert all(event["rule"] == "weird" for event in rule_events)
    assert [event.get("target", {}).get("id") for event in rule_events] == [
        None, "first", "first", "second", "second", "steady", "steady", "lasting", "lasting",
    ]
    assert look(save)["concentration"] == "Weird"
    assert not actor_view(save, "steady")["frightened"] and not actor_view(save, "outside")["frightened"]
    assert "HP 40/40" in run("npc", save, "second")

    freed = spell_result(save, "first-saves", "enemy-melee", "", 20, 1, 20)["details"]
    assert freed["delayed_damage"] == []
    assert [(event["rule"], event["type"]) for event in freed["rule_events"]] == [
        ("weird", "repeat-save-resolved"), ("weird", "condition-cleaned-up"),
    ]
    assert not actor_view(save, "first")["frightened"]
    assert actor_view(save, "second")["frightened"] and actor_view(save, "lasting")["frightened"]
    assert look(save)["concentration"] == "Weird"
    burned = spell_result(save, "second-fails", "enemy-melee", "", 20, 1, 1, 5, 5, 5, 5)["details"]
    assert burned["delayed_damage"] == [{**psychic("worker", "second", 20, 10), "spell": "weird"}]
    assert [(event["rule"], event["type"]) for event in burned["rule_events"]] == [
        ("weird", "repeat-save-resolved"),
    ]
    assert "HP 30/40" in run("npc", save, "second")
    spell_result(save, "steady-misses", "enemy-melee", "", 1)
    blocked = spell_result(save, "lasting-fails", "enemy-turn", "", 1, 1, 1, 1, 1)
    assert blocked["details"]["delayed_damage"][0]["target"] == "lasting"

    hit = spell_result(save, "outside-breaks-focus", "enemy-melee", "", 18, 1, 1)
    ended = [(row["type"], row["target"]) for row in hit["details"]["condition_events"]]
    assert ended == [("condition-concentration-ended", "second"), ("condition-concentration-ended", "lasting")]
    assert [(event["rule"], event["type"], event["target"]["id"])
            for event in hit["details"]["rule_events"]] == [
        ("weird", "condition-cleaned-up", "second"),
        ("weird", "condition-cleaned-up", "lasting"),
    ]
    assert hit["details"]["delayed_damage"] == [] and not look(save)["concentration"]
    assert not actor_view(save, "second")["frightened"] and not actor_view(save, "lasting")["frightened"]


def archmage_casts(save):
    start_caster(save, 17)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "guard", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,guard", 9, 18, 1)
    # The caster and another NPC are both in the burst with the player.
    cast = spell_result(save, "enemy-cast", "enemy-cast", "weird 4,4", 1, 1, 1, 20)["details"]
    assert [row["id"] for row in cast["area_cast"]["targets"]] == ["worker", "mage", "guard"]
    assert [event["type"] for event in cast["rule_events"]] == [
        "area-targets-selected", "saving-throw", "save-condition-resolved",
        "saving-throw", "save-condition-resolved", "saving-throw", "save-condition-resolved",
        "repeat-save-resolved", "condition-cleaned-up",
    ]
    assert cast["condition_events"][-1]["type"] == "condition-saved"
    assert cast["condition_events"][-1]["target"] == "mage"
    assert not actor_view(save, "mage")["frightened"]
    assert actor_view(save, "worker")["frightened"] and actor_view(save, "guard")["frightened"]
    assert "Level 9 slots: 0" in run("npc", save, "mage")
    hit = spell_result(save, "break-focus", "cast", "magic-missile mage", 1, 1, 1, 1)["details"]
    assert [(row["type"], row["target"]) for row in hit["condition_events"]] == [
        ("condition-concentration-ended", "worker"), ("condition-concentration-ended", "guard"),
    ]
    assert hit["delayed_damage"] == []
    assert [(event["rule"], event["type"], event["target"]["id"])
            for event in hit["rule_events"]] == [
        ("weird", "condition-cleaned-up", "worker"),
        ("weird", "condition-cleaned-up", "guard"),
    ]
    assert not actor_view(save, "worker")["frightened"] and not actor_view(save, "guard")["frightened"]


def migrates_active_spell(save):
    start_caster(save, 17)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    spell_result(save, "fear", "cast", "phantasmal-killer@9 mage", 1)
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; PRAGMA user_version=30;")
    assert look(save)["concentration"] == "Phantasmal Killer"
    assert actor_view(save, "mage")["frightened"]
    tick = spell_result(save, "repeat", "enemy-melee", "", 20, 1, 1, *([2] * 9))["details"]
    assert tick["delayed_damage"] == [psychic("worker", "mage", 18, 18)]
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-weird-") as directory:
        root = Path(directory)
        player_casts(root / "player.sqlite")
        archmage_casts(root / "archmage.sqlite")
        migrates_active_spell(root / "migration.sqlite")
    print("Weird area targeting, independent saves, shared concentration, and migration passed.")
