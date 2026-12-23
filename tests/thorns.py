"""Check movement damage, interrupted paths, and wounds through the public CLI."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from potions import grant
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def caltrops_stop_and_heal(save):
    start_caster(save, 5)
    grant(save, "caltrops", "Caltrops (bag of 20)")
    grant(save, "potion", "Potion of Healing")
    add_mage(save, 13)
    for x in range(1, 10):
        for y in (3, 5):
            place(save, x, y, "wall")
    original_hp = look(save)["hp"]
    placed, = spell_result(save, "spread", "spread-caltrops", "4,4")["details"]["hazard_events"]
    assert placed["item"] == "caltrops" and look(save)["hazard_cells"] == [[4, 4]]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM inventory WHERE name LIKE 'Caltrops%'").fetchone() == (0,)
    spell_result(save, "mage-holds", "enemy-turn", "")
    result = spell_result(save, "careful", "step-careful", "4,4")
    assert result["rolls"] == [] and result["details"]["hazard_events"][0]["type"] == "crossed-carefully"
    assert actor_view(save, "worker")["movement_feet"] == 20
    spell_result(save, "step-back", "step", "3,4")
    result = spell_result(save, "hurry", "step", "6,4", 1)
    cut, = result["details"]["hazard_events"]
    assert cut["dc"] == 15 and cut["damage"] == 1 and cut["movement_halted"] and cut["caltrops_wound"]
    actor = actor_view(save, "worker")
    assert [actor["x"], actor["y"]] == [4, 4] and actor["movement_feet"] == 0 and actor["movement_halted"]
    assert look(save)["hp"] == original_hp - 1
    assert "beyond your remaining movement" in play(save, "cannot-leave", "step", "5,4", fail=True)

    spell_result(save, "end-turn", "end-turn", "")
    spell_result(save, "mage-holds-again", "enemy-turn", "")
    actor = actor_view(save, "worker")
    assert actor["movement_feet"] == 20 and actor["caltrops_wound"] and not actor["movement_halted"]
    result = spell_result(save, "heal", "drink", "", 1, 1)
    assert result["details"]["healing"]["restored"] == 1 and not look(save)["caltrops_wound"]
    assert actor_view(save, "worker")["movement_feet"] == 30


def thunderwave_across_spikes(save):
    start_caster(save, 5)
    add_mage(save, 9)
    run("npc-defense", save, "mage", "piercing", "resistance")
    result = spell_result(save, "thorns", "cast", "spike-growth 11,4")
    assert result["details"]["hazard_events"][0]["spell"] == "spike-growth" and result["rolls"] == []
    view = look(save)
    assert [7, 4] in view["difficult_cells"] and [6, 4] not in view["difficult_cells"]
    assert view["concentration"] == "Spike Growth" and actor_view(save, "mage")["visible_to_player"]
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "6,4")
    result = spell_result(save, "push", "cast", "thunderwave 15,4", 1, 1, 1, 1, 2, 3, 4)
    parent = result["details"]["area_cast"]
    assert parent["spell"] == "thunderwave" and parent["damage_pool"] == 2
    assert [(hit["id"], hit["damage"]) for hit in parent["targets"]] == [("mage", 2)]
    push, = result["details"]["forced_moves"]
    assert push["from"] == [9, 4] and push["to"] == [11, 4] and push["moved_feet"] == 10
    hits = result["details"]["hazard_events"]
    assert [(hit["square"], hit["damage"], hit["damage_type"]) for hit in hits] == [
        ([10, 4], 1, "piercing"), ([11, 4], 3, "piercing"),
    ]
    assert result["details"]["event_ownership"] == [
        {"parent": {"collection": "area_cast", "index": 0},
         "child": {"collection": "area_targets", "index": 0}},
        {"parent": {"collection": "area_targets", "index": 0},
         "child": {"collection": "rule_events", "index": 0}},
        {"parent": {"collection": "area_cast", "index": 0},
         "child": {"collection": "forced_moves", "index": 0}},
        {"parent": {"collection": "forced_moves", "index": 0},
         "child": {"collection": "hazard_events", "index": 0}},
        {"parent": {"collection": "forced_moves", "index": 0},
         "child": {"collection": "hazard_events", "index": 1}},
    ]
    return result


def durable_thorns_state(save):
    with sqlite3.connect(save) as db:
        return tuple(db.execute(f"SELECT * FROM {table} ORDER BY 1").fetchall()
                     for table in ("play_state", "encounter", "encounter_fighter", "encounter_hazard", "game_event"))


def careful_step_through_own_spikes(save):
    start_caster(save, 5)
    add_mage(save, 13)
    spell_result(save, "spikes", "cast", "spike-growth 8,4")
    spell_result(save, "hold", "enemy-turn", "")
    hp = look(save)["hp"]
    result = spell_result(save, "careful", "step-careful", "4,4", 1, 1, 1)
    dmg = next(event for event in result["details"]["hazard_events"] if event["type"] == "damage")
    assert dmg["square"] == [4, 4] and dmg["damage"] == 2 and look(save)["hp"] == hp - 2
    assert look(save)["concentration"] is None and look(save)["difficult_cells"] == []
    assert actor_view(save, "worker")["movement_feet"] == 10


def npc_wound_and_recovery(save):
    start_caster(save, 5)
    grant(save, "caltrops", "Caltrops (bag of 20)")
    add_mage(save, 7)
    run("npc-goal", save, "mage", "hunt")
    for x in range(1, 10):
        for y in (3, 5):
            place(save, x, y, "wall")
    spell_result(save, "spread", "spread-caltrops", "4,4")
    result = spell_result(save, "hunt", "enemy-turn", "", 1, 1)
    cut, = result["details"]["hazard_events"]
    assert cut["caltrops_wound"] and cut["target"] == "mage"
    actor = actor_view(save, "mage")
    assert actor["x"] == 4 and actor["movement_halted"] and "misses" in result["message"]
    spell_result(save, "wait", "end-turn", "")
    assert actor_view(save, "mage")["movement_feet"] == 20
    result = spell_result(save, "heal", "enemy-cast", "cure-wounds@2", 1, 1)
    assert result["details"]["healing"]["restored"] == 1 and not actor_view(save, "mage")["caltrops_wound"]


def upgrade_existing_zones(save):
    start_caster(save, 5)
    add_mage(save, 12)
    spell_result(save, "fog", "cast", "fog-cloud 9,4")
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "grease", "cast", "grease 5,4")
    before = look(save)
    with sqlite3.connect(save) as db:
        db.executescript(
            "ALTER TABLE encounter_fighter DROP COLUMN movement_halted;"
            "ALTER TABLE play_state DROP COLUMN caltrops_wound;"
            "ALTER TABLE npc_combatant DROP COLUMN caltrops_wound;"
            "PRAGMA user_version=39;"
        )
    after = look(save)
    assert before["cloud_cells"] == after["cloud_cells"] and before["hazard_cells"] == after["hazard_cells"]
    assert after["concentration"] == "Fog Cloud" and not after["caltrops_wound"]
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-thorns-") as directory:
        root = Path(directory)
        caltrops_stop_and_heal(root / "caltrops.sqlite")
        forced = root / "forced.sqlite"
        repeated = root / "forced-repeat.sqlite"
        first = thunderwave_across_spikes(forced)
        second = thunderwave_across_spikes(repeated)
        assert first == second
        assert durable_thorns_state(forced) == durable_thorns_state(repeated)
        careful_step_through_own_spikes(root / "spikes.sqlite")
        npc_wound_and_recovery(root / "npc.sqlite")
        upgrade_existing_zones(root / "upgrade.sqlite")
    print("Caltrops, wound healing, difficult terrain, and forced movement through Spike Growth passed.")
