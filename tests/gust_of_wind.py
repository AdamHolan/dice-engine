"""Exercise a persistent line, headwind routing, and bonus-action redirection."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def encounter(save, enemy_x):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "watch", "hunt")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=?,y=4 WHERE npc_id='watch'", (enemy_x,))


def corridor(save):
    encounter(save, 6)
    for y in (3, 6):
        for x in range(1, 16):
            place(save, x, y, "wall")
    slots_before = look(save)["spell_slots"]
    cast = spell_result(save, "gust", "cast", "gust-of-wind 15,4", 1)
    assert cast["details"]["wind_save"] == {
        "target": "watch", "ability": "str", "total": 2, "dc": 12, "saved": False,
    }
    push, = cast["details"]["forced_moves"]
    assert push["effect"] == "gust-of-wind" and push["from"] == [6, 4] and push["to"] == [9, 4]
    assert push["moved_feet"] == 15 and actor_view(save, "watch")["movement_feet"] == 30
    assert [4, 5] in look(save)["wind_cells"] and [4, 3] not in look(save)["wind_cells"]
    assert look(save)["spell_slots"][1] == slots_before[1] - 1
    assert look(save)["concentration"] == "Gust of Wind"
    with sqlite3.connect(save) as db:
        deadline, = db.execute("SELECT concentration_until FROM play_state").fetchone()
    spell_result(save, "advance", "enemy-turn", "")
    assert actor_view(save, "watch")["x"] == 6 and actor_view(save, "watch")["movement_feet"] == 0

    # The direction is saved, and the line follows the caster's movement.
    play(save, "shift", "step", "4,4")
    assert [4, 4] not in look(save)["wind_cells"] and [5, 4] in look(save)["wind_cells"]
    spell_result(save, "redirect", "aim-wind", "4,1")
    assert look(save)["gust_of_wind"] and look(save)["wind_cells"] == []
    assert look(save)["spell_slots"][1] == slots_before[1] - 1
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT concentration_until FROM play_state").fetchone() == (deadline,)
    assert "already used your bonus action" in play(save, "again", "aim-wind", "15,4", fail=True)
    # Redirecting the line spends the bonus action but still permits an action spell.
    result = spell_result(save, "missile", "cast", "magic-missile watch", 1, 1, 1)
    assert "6 force damage" in result["message"] and "wind_save" not in result["details"]
    result = spell_result(save, "hit", "enemy-turn", "", 18, 2, 1)
    assert "Concentration breaks" in result["message"] and not look(save)["gust_of_wind"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM gust_of_wind").fetchone() == (0,)


def cheaper_route_and_later_push(save):
    encounter(save, 10)
    result = spell_result(save, "gust", "cast", "gust-of-wind@3 15,4", 20)
    assert result["details"]["wind_save"]["saved"] and "forced_moves" not in result["details"]
    assert result["details"]["spell_slot_deltas"][2] == -1
    passed = spell_result(save, "detour", "enemy-turn", "", 1)
    assert "misses" in passed["message"] and actor_view(save, "watch")["x"] == 4
    assert actor_view(save, "watch")["y"] == 3
    # Turning the line on an occupied square is harmless until its occupant's next turn.
    aimed = spell_result(save, "redirect", "aim-wind", "4,3")
    assert "forced_moves" not in aimed["details"] and [4, 3] in look(save)["wind_cells"]
    later = spell_result(save, "pass", "end-turn", "", 1)
    assert later["details"]["wind_save"]["target"] == "watch"
    push, = later["details"]["forced_moves"]
    assert push["from"] == [4, 3] and push["to"] == [6, 1] and push["stop"] == "board edge"
    assert actor_view(save, "watch")["movement_feet"] == 30


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-gust-") as directory:
        root = Path(directory)
        corridor(root / "corridor.sqlite")
        cheaper_route_and_later_push(root / "detour.sqlite")
    print("Gust of Wind turn starts, forced movement, weighted paths, redirect, and concentration passed.")
