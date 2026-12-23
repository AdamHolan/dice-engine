"""Exercise frightened movement, repeat saves and concentration with fixed dice."""

from pathlib import Path
import sqlite3
import tempfile

from acid_arrow import burn
from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def psychic(source, target, rolled, damage):
    return {**burn(source, target, rolled, damage), "spell": "phantasmal-killer", "damage_type": "psychic"}


def player_casts(save):
    start_caster(save, 9)
    assert "phantasmal-killer" in look(save)["prepared_spells"]
    play(save, "unprepare", "unprepare-spell", "phantasmal-killer")
    assert "phantasmal-killer" not in look(save)["prepared_spells"]
    play(save, "prepare", "prepare-spell", "phantasmal-killer")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-defense", save, "mage", "psychic", "resistance")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    assert "supported slot level" in play(save, "low", "cast", "phantasmal-killer@3 mage", fail=True)
    resisted = spell_result(save, "resists", "cast", "phantasmal-killer mage", 20)["details"]
    assert resisted["condition_events"][0]["type"] == "condition-resisted"
    assert resisted["spell_slot_deltas"][3] == -1
    assert not look(save)["concentration"] and not actor_view(save, "mage")["frightened"]
    spell_result(save, "miss", "enemy-melee", "", 1)
    cast = spell_result(save, "start", "cast", "phantasmal-killer@5 mage", 1)["details"]
    assert [(event["rule"], event["type"]) for event in cast["rule_events"]] == [
        ("phantasmal-killer", "saving-throw"), ("phantasmal-killer", "save-condition-resolved"),
    ]
    assert cast["spell_slot_deltas"][4] == -1
    assert cast["delayed_damage"] == [] and "HP 99/99" in run("npc", save, "mage")
    assert look(save)["concentration"] == "Phantasmal Killer" and actor_view(save, "mage")["frightened"]
    assert "Missing a manual d10" in play(save, "repeat", "enemy-melee", "--dice", "20", "1", "1", "3", fail=True)
    assert "HP 99/99" in run("npc", save, "mage")
    assert actor_view(save, "mage")["current"] and actor_view(save, "mage")["frightened"]

    # Fear imposes disadvantage on the attack before the repeat save rolls.
    failed = spell_result(save, "repeat", "enemy-melee", "", 20, 1, 1, *([3] * 5))
    assert "misses" in failed["message"]
    assert failed["details"]["delayed_damage"] == [psychic("worker", "mage", 15, 7)]
    assert failed["details"]["condition_events"][0]["type"] == "condition-save-failed"
    assert [(event["rule"], event["type"]) for event in failed["details"]["rule_events"]] == [
        ("phantasmal-killer", "repeat-save-resolved"),
    ]
    assert "HP 92/99" in run("npc", save, "mage") and actor_view(save, "mage")["frightened"]
    replay = spell_result(save, "repeat", "enemy-melee", "", 20, 1, 1, *([3] * 5))
    assert replay["replayed"] and replay["details"] == failed["details"]
    assert "HP 92/99" in run("npc", save, "mage")
    spell_result(save, "pass", "end-turn", "")
    saved = spell_result(save, "overcome", "enemy-melee", "", 20, 1, 20)["details"]
    assert saved["delayed_damage"] == []
    assert [event["type"] for event in saved["condition_events"]] == ["condition-save-succeeded", "condition-saved"]
    assert [(event["rule"], event["type"]) for event in saved["rule_events"]] == [
        ("phantasmal-killer", "repeat-save-resolved"), ("phantasmal-killer", "condition-cleaned-up"),
    ]
    assert not actor_view(save, "mage")["frightened"] and not look(save)["concentration"]

    run("npc-defense", save, "mage", "psychic", "immunity")
    spell_result(save, "cast-again", "cast", "phantasmal-killer mage", 1)
    for turn in range(10):
        failed = spell_result(save, f"immune-{turn}", "enemy-melee", "", 20, 1, 1, 1, 1, 1, 1)["details"]
        assert failed["delayed_damage"] == [psychic("worker", "mage", 4, 0)]
        if turn < 9:
            assert look(save)["concentration"] == "Phantasmal Killer"
            spell_result(save, f"pass-{turn}", "end-turn", "")
    assert not actor_view(save, "mage")["frightened"] and not look(save)["concentration"]


def enemy_casts(save):
    start_caster(save, 9)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=40,max_hp=40")
    play(save, "ward", "cast", "shield-of-faith")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage,watch", 9, 18, 1)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=6,y=4 WHERE npc_id='mage'")
        db.execute("UPDATE encounter_fighter SET x=3,y=3 WHERE npc_id='watch'")
    cast = spell_result(save, "fear", "enemy-cast", "phantasmal-killer", 1)
    assert cast["details"]["hp_delta"] == 0
    assert [event["type"] for event in cast["details"]["rule_events"]] == [
        "saving-throw", "save-condition-resolved",
    ]
    assert look(save)["concentration"] == "Shield of Faith" and actor_view(save, "worker")["frightened"]
    assert "cannot willingly move closer" in play(save, "closer", "step", "4,4", fail=True)
    result = spell_result(save, "swing", "attack", "watch", 20, 1, 1, 2, 2, 2, 2, 1)
    assert "misses" in result["message"] and "Concentration breaks" in result["message"]
    assert result["details"]["delayed_damage"] == [psychic("mage", "worker", 8, 8)]
    assert not look(save)["concentration"]

    spell_result(save, "guard-miss", "enemy-melee", "", 1)
    spell_result(save, "hold", "enemy-turn", "")
    place(save, 4, 4, "wall")
    assert actor_view(save, "worker")["frightened"]
    # The wall blocks sight to the mage but leaves the adjacent guard visible.
    # A natural 1 still misses, and a single supplied attack die is enough.
    result = spell_result(save, "out-of-sight", "attack", "watch", 1, 20)["details"]
    assert result["delayed_damage"] == []
    assert [event["type"] for event in result["condition_events"]] == ["condition-save-succeeded", "condition-saved"]
    assert not actor_view(save, "worker")["frightened"] and look(save)["hp"] == 32


def concentration_breaks(save):
    start_caster(save, 9)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 9, 18)
    spell_result(save, "fear", "enemy-cast", "phantasmal-killer", 1)
    hit = spell_result(save, "missiles", "cast", "magic-missile mage", 1, 1, 1, 1)
    assert "concentration breaks" in hit["message"]
    assert hit["details"]["condition_events"][0]["type"] == "condition-concentration-ended"
    assert [(event["rule"], event["type"]) for event in hit["details"]["rule_events"]] == [
        ("phantasmal-killer", "condition-cleaned-up"),
    ]
    assert hit["details"]["delayed_damage"] == [] and not actor_view(save, "worker")["frightened"]


def prior_save_has_pending_arrow(save):
    start_caster(save, 9)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 18, 1)
    spell_result(save, "arrow", "cast", "acid-arrow mage", 18, 16, 1, 1, 1, 1)
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified; PRAGMA user_version=29;")
    assert actor_view(save, "mage")["acid_arrow_pending"]
    tick = spell_result(save, "burn", "enemy-melee", "", 1, 2, 3)
    assert tick["details"]["delayed_damage"] == [burn("worker", "mage", 5, 5)]
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-phantasmal-killer-") as directory:
        root = Path(directory)
        player_casts(root / "player.sqlite")
        enemy_casts(root / "enemy.sqlite")
        concentration_breaks(root / "concentration.sqlite")
        prior_save_has_pending_arrow(root / "migration.sqlite")
    print("Phantasmal Killer saves, psychic damage, movement, sight, concentration, replay and migration passed.")
