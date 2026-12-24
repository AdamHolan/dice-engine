"""Exercise forced movement through the board, turn budgets and Moonbeam."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def wave_into_moonbeam(save):
    start_caster(save, 5)
    for name in ("far", "near"):
        run("npc-add", save, name, name.capitalize(), "Willowbank", "archmage", "99", "0", "0")
        run("npc-goal", save, name, "hold")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-defense", save, "far", "thunder", "resistance")
    spell_result(save, "fight", "fight", "far,near,watch", 19, 16, 13, 10)
    with sqlite3.connect(save) as db:
        db.executemany("UPDATE encounter_fighter SET x=?,y=? WHERE npc_id=?",
                       [(5, 4, "far"), (4, 4, "near"), (4, 5, "watch")])
    spell_result(save, "beam", "cast", "moonbeam 7,4")
    spell_result(save, "far-holds", "enemy-turn", "")
    spell_result(save, "near-misses", "enemy-melee", "", 1)
    spell_result(save, "watch-misses", "enemy-melee", "", 1)
    assert "Missing a manual d10" in play(
        save, "wave", "cast", "thunderwave@2 8,4", "--dice", "3", "3", "3", "1", "1", "20", "1", "2", fail=True
    )
    assert actor_view(save, "far")["x"] == 5 and "HP 99/99" in run("npc", save, "far")
    result = spell_result(save, "wave", "cast", "thunderwave@2 8,4",
                          3, 3, 3, 1, 1, 20, 1, 2, 2, 1, 3, 3, 20, 2, 2)
    details = result["details"]
    # Only the nested Moonbeam exposures belong to the earlier paid cast.
    hits = [e for e in details["rule_events"] if e["type"] == "damage"]
    assert [(e["rule"], e.get("origin_cast_id")) for e in hits] == (
        [("native-area", None)] * 3 + [("moonbeam", "beam")] * 3)
    assert details["spell_slot_deltas"][1] == -1
    assert [(row["id"], row["damage"]) for row in details["area_cast"]["targets"]] == [
        ("far", 4), ("near", 9), ("watch", 4),
    ]
    assert details["forced_moves"] == [
        {"effect": "thunderwave", "target": "far", "from": [5, 4], "to": [7, 4],
         "requested_feet": 10, "moved_feet": 10, "stop": None, "moonbeam_damage": 4},
        {"effect": "thunderwave", "target": "near", "from": [4, 4], "to": [6, 4],
         "requested_feet": 10, "moved_feet": 10, "stop": None, "moonbeam_damage": 6},
    ]
    assert "opportunity" not in result["message"]
    assert "HP 89/99" in run("npc", save, "far")  # Also takes 2 damage as its own turn begins.
    assert "HP 84/99" in run("npc", save, "near")
    assert actor_view(save, "near")["movement_feet"] == 30 and actor_view(save, "worker")["reaction_available"]
    assert look(save)["concentration"] == "Moonbeam"


def shove_contests_and_terrain(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    place(save, 5, 4, "wall")
    spell_result(save, "fight", "fight", "watch", 18, 1)
    assert actor_view(save, "watch")["x"] == 4
    tied = spell_result(save, "tie", "shove", "watch", 9, 10)["details"]["shove"]
    assert tied == {"target": "watch", "won": False, "automatic": False, "athletics": 11, "defense": 11}
    assert "already spent your action" in play(save, "second-shove", "shove", "watch", fail=True)
    spell_result(save, "end-first", "end-turn", "")
    spell_result(save, "miss", "enemy-melee", "", 1)
    blocked = spell_result(save, "wall", "shove", "watch", 20, 1)["details"]
    assert blocked["shove"]["won"]
    assert blocked["forced_moves"][0]["moved_feet"] == 0 and blocked["forced_moves"][0]["stop"] == "terrain"
    assert actor_view(save, "watch")["x"] == 4
    spell_result(save, "end-second", "end-turn", "")
    spell_result(save, "miss-again", "enemy-melee", "", 1)
    place(save, 5, 4, "clear")
    result = spell_result(save, "push", "shove", "watch", 20, 1)
    assert result["details"]["forced_moves"][0]["to"] == [5, 4]
    assert actor_view(save, "watch")["movement_feet"] == 30 and actor_view(save, "worker")["reaction_available"]
    assert "opportunity" not in result["message"]
    spell_result(save, "follow", "step", "4,4")
    spell_result(save, "end-third", "end-turn", "")
    spell_result(save, "guard-misses", "enemy-melee", "", 1)
    spell_result(save, "beam", "cast", "moonbeam 7,4")
    spell_result(save, "guard-misses-again", "enemy-melee", "", 1)
    result = spell_result(save, "into-beam", "shove", "watch", 20, 1, 1, 2, 3)
    assert result["details"]["forced_moves"][0]["moonbeam_damage"] == 5
    assert actor_view(save, "worker")["current"] and "HP 6/11" in run("npc", save, "watch")


def npc_wave_stops_at_an_occupied_square(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,watch", 8, 19, 1)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=1,y=4 WHERE npc_id='watch'")
        db.executescript("ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense;"
                         "UPDATE encounter SET zone_used=1; PRAGMA user_version=33;")
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (33,)
    look(save)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT zone_used FROM encounter").fetchone() == (2,)
    result = spell_result(save, "wave", "enemy-cast", "thunderwave 1,4", 1, 1, 1, 20)
    push, = result["details"]["forced_moves"]
    assert push["target"] == "worker" and push["from"] == [3, 4] and push["to"] == [2, 4]
    assert push["moved_feet"] == 5 and push["stop"] == "occupied square"
    assert actor_view(save, "worker")["x"] == 2 and look(save)["hp"] == 8


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-forced-movement-") as directory:
        root = Path(directory)
        wave_into_moonbeam(root / "moonbeam.sqlite")
        shove_contests_and_terrain(root / "shove.sqlite")
        npc_wave_stops_at_an_occupied_square(root / "npc.sqlite")
    print("Thunderwave, shove, occupied squares, walls, and two forced Moonbeam entries passed.")
