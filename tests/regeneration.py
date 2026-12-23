"""Keep Regenerate's initial cast, turn-start ticks, and elapsed time in agreement."""

import sqlite3
import tempfile
from pathlib import Path

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def ticks(save, action_id, action, target="", *dice):
    return spell_result(save, action_id, action, target, *dice)["details"]["recurring_heals"]


def blocked_tick(save):
    start_caster(save, 13)
    with sqlite3.connect(save) as db:
        db.executescript("UPDATE play_state SET max_hp=60,hp=10; DROP TABLE recurring_heal; ALTER TABLE npc_combatant DROP COLUMN acid_defense; ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified; PRAGMA user_version=27;")
    before = look(save)
    applied = spell_result(save, "regenerate", "cast", "regenerate", 1, 1, 1, 1)
    assert applied["details"]["healing"]["restored"] == 19
    assert applied["details"]["spell_slot_deltas"][6] == -1
    assert look(save)["seconds"] == before["seconds"] + 60
    assert look(save)["regeneration_until"] == before["seconds"] + 3660
    assert look(save)["hp"] == 29 and not look(save)["concentration"]
    assert not applied["details"]["recurring_heals"]
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    opened = ticks(save, "fight", "fight", "mage", 18, 1)
    assert opened[0]["restored"] == 1 and look(save)["hp"] == 30
    assert "outside combat" in play(save, "too-long", "cast", "regenerate", fail=True)
    play(save, "pass", "end-turn")
    chilled = spell_result(save, "chill", "enemy-cast", "chill-touch", 18, 16, 1, 1, 1, 1)
    assert chilled["details"]["recurring_heals"] == [
        {"spell": "regenerate", "caster": "worker", "target": "worker", "ticks": 1,
         "amount": 1, "restored": 0, "blocked": True}
    ]
    assert look(save)["hp"] == 26 and look(save)["hp"] == 26
    replay = spell_result(save, "chill", "enemy-cast", "chill-touch", 18, 16, 1, 1, 1, 1)
    assert replay["replayed"] and replay["details"] == chilled["details"]
    play(save, "pass-after-chill", "end-turn")
    resumed = ticks(save, "miss", "enemy-cast", "chill-touch", 1, 2)
    assert resumed[0]["restored"] == 1 and not resumed[0]["blocked"] and look(save)["hp"] == 27


def heals_npc_on_its_turn(save):
    start_caster(save, 15)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "40", "0", "0")
    applied = spell_result(save, "regenerate-npc", "cast", "regenerate@8 mage", 2, 2, 2, 2)["details"]
    assert applied["healing"]["target_kind"] == "npc"
    assert applied["healing"]["restored"] == 23 and applied["spell_slot_deltas"][7] == -1
    play(save, "minute", "wait", "1")
    assert "HP 73/99" in run("npc", save, "mage")
    opened = ticks(save, "fight", "fight", "mage", 1, 18)
    assert opened[0]["target"] == "mage" and opened[0]["restored"] == 1
    assert actor_view(save, "mage")["regeneration_until"] > look(save)["seconds"]
    assert not ticks(save, "wizard-misses", "enemy-melee", "", 1)
    assert "HP 74/99" in run("npc", save, "mage")


def rescue_at_start_of_turn(save):
    start_caster(save, 13)
    play(save, "regenerate", "cast", "regenerate", "--dice", "1", "1", "1", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=1")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    assert look(save)["hp"] == 2
    play(save, "pass", "end-turn")
    rescued = ticks(save, "downing-hit", "enemy-cast", "magic-missile", 1, 1, 1)
    assert rescued[0]["restored"] == 1 and look(save)["hp"] == 1
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT death_successes,death_failures FROM play_state").fetchone() == (0, 0)


def expiry_and_partial_intervals(save):
    start_caster(save, 13)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET max_hp=1000,hp=10")
    play(save, "regenerate", "cast", "regenerate", "--dice", "1", "1", "1", "1")
    for minute in range(6):
        play(save, f"wait-{minute}", "wait", "10")
    assert look(save)["regeneration_until"] == 0
    assert look(save)["hp"] == 29 + 599
    play(save, "no-more-ticks", "wait", "1")
    assert look(save)["hp"] == 29 + 599


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-regeneration-") as directory:
        root = Path(directory)
        blocked_tick(root / "chill.sqlite")
        heals_npc_on_its_turn(root / "npc.sqlite")
        rescue_at_start_of_turn(root / "recovery.sqlite")
        expiry_and_partial_intervals(root / "expiry.sqlite")
    print("Regenerate's initial heal, turn timing, reload, interrupted ticks, and expiration passed.")
