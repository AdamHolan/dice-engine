"""Check wall geometry, directional heat, movement costs, and cover through CLI play."""

from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def fire_wall_burns_another_casters_web(save):
    start_caster(save, 7)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,watch", 12, 19, 1)
    position(save, "mage", 13, 4)
    position(save, "watch", 9, 4)
    spell_result(save, "web", "enemy-cast", "web 8,4")
    spell_result(save, "wait", "end-turn", "", 1)
    spell_result(save, "watch-struggles", "enemy-turn", "", 1)
    spell_result(save, "mage-holds", "enemy-turn", "")
    assert actor_view(save, "watch")["restrained"]
    before_slots = look(save)["spell_slots"]
    assert "off the wall's line" in play(save, "bad-side", "cast", "wall-of-fire 8,2 8,6 8,4", fail=True)
    assert look(save)["spell_slots"] == before_slots

    result = spell_result(save, "fire", "cast", "wall-of-fire 8,2 8,6 9,4")
    created, = result["details"]["hazard_events"]
    assert created["spell"] == "wall-of-fire" and created["end"] == [8, 6]
    view = look(save)
    assert view["spell_wall_cells"] == [[8, y] for y in range(2, 7)]
    assert [9, 4] in view["wall_heat_cells"] and [7, 4] not in view["wall_heat_cells"]
    assert not actor_view(save, "watch")["visible_to_player"]
    result = spell_result(save, "watch-burns", "enemy-turn", "", 1, *([1] * 5))
    failed, burned, lit, fire = result["details"]["hazard_events"]
    assert failed["type"] == "break-free" and not failed["escaped"]
    assert burned["spell"] == "web" and burned["square"] == [9, 4]
    assert lit["spell"] == "burning-web" and fire["trigger"] == "turn-end" and fire["damage"] == 5
    assert not actor_view(save, "watch")["restrained"]
    assert [9, 4] not in look(save)["lightly_obscured_cells"] and [10, 4] in look(save)["lightly_obscured_cells"]
    assert look(save)["concentration"] == "Wall of Fire"
    spell_result(save, "mage-holds-again", "enemy-turn", "")
    assert "A spell area obscures" in play(save, "blocked", "cast", "magic-missile watch", fail=True)


def wall_of_fire_initial_save(save):
    start_caster(save, 9)
    add_mage(save, 7)
    result = spell_result(save, "wall", "cast", "wall-of-fire@5 7,2 7,6 6,4", *([2] * 6), 20)
    created, hit = result["details"]["hazard_events"]
    assert result["details"]["spell_slot_deltas"][4] == -1
    assert created["spell"] == "wall-of-fire" and hit["trigger"] == "cast"
    assert hit["saved"] and hit["damage"] == 6
    assert [6, 4] in look(save)["wall_heat_cells"] and [8, 4] not in look(save)["wall_heat_cells"]
    result = spell_result(save, "hold", "enemy-turn", "", *([1] * 6))
    hit, = result["details"]["hazard_events"]
    assert hit["trigger"] == "turn-end" and hit["damage"] == 6
    assert all(roll["sides"] == 8 for roll in result["rolls"])
    spell_result(save, "default-facing", "cast", "wall-of-fire 7,1 7,2")
    assert [8, 2] in look(save)["wall_heat_cells"] and [6, 2] not in look(save)["wall_heat_cells"]


def wall_of_thorns_crossing(save):
    start_caster(save, 11)
    add_mage(save, 12)
    spell_result(save, "thorns", "cast", "wall-of-thorns 5,1 5,9")
    view = look(save)
    assert view["terrain_costs"] == [[5, y, 4] for y in range(1, 10)]
    assert not actor_view(save, "mage")["visible_to_player"]
    spell_result(save, "mage-holds", "enemy-turn", "")
    assert "beyond your remaining movement" in play(save, "too-far", "step", "7,4", fail=True)
    result = spell_result(save, "cross", "step", "6,4", 20, *([2] * 7), 20)
    hit, = result["details"]["hazard_events"]
    assert hit["trigger"] == "entry" and hit["saved"] and hit["damage_type"] == "slashing" and hit["damage"] == 7
    assert actor_view(save, "worker")["movement_feet"] == 0 and actor_view(save, "mage")["visible_to_player"]


def blade_barrier_cover_and_entry(save):
    start_caster(save, 11)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    position(save, "watch", 9, 4)
    spell_result(save, "wall", "cast", "blade-barrier 7,1 7,9")
    assert actor_view(save, "watch")["visible_to_player"]
    assert [7, 4] in look(save)["spell_cover_cells"] and [7, 4, 2] in look(save)["terrain_costs"]
    spell_result(save, "watch-holds", "enemy-turn", "")
    result = spell_result(save, "shoot", "shoot", "watch", 13)
    assert "misses" in result["message"] and "Three-quarters cover gives +5 AC" in result["message"]
    spell_result(save, "watch-holds-again", "enemy-turn", "")
    result = spell_result(save, "enter", "step", "7,4", 20, *([1] * 6), 20)
    hit, = result["details"]["hazard_events"]
    assert hit["trigger"] == "entry" and hit["saved"] and hit["damage"] == 3
    assert actor_view(save, "worker")["movement_feet"] == 5


def path_goes_around_thorns(save):
    start_caster(save, 11)
    add_mage(save, 12)
    spell_result(save, "wall", "cast", "wall-of-thorns 5,3 5,5")
    spell_result(save, "hold", "enemy-turn", "")
    result = spell_result(save, "route", "step", "7,4")
    assert result["rolls"] == [] and "hazard_events" not in result["details"]
    assert actor_view(save, "worker")["movement_feet"] == 10


def upgrade_existing_web(save):
    start_caster(save, 5)
    add_mage(save, 9)
    spell_result(save, "web", "cast", "web 8,4", 1)
    with sqlite3.connect(save) as db:
        db.execute("PRAGMA user_version=42")
    assert actor_view(save, "mage")["restrained"] and look(save)["concentration"] == "Web"
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-walls-") as directory:
        root = Path(directory)
        fire_wall_burns_another_casters_web(root / "fire-and-web.sqlite")
        wall_of_fire_initial_save(root / "fire.sqlite")
        wall_of_thorns_crossing(root / "thorns.sqlite")
        blade_barrier_cover_and_entry(root / "blades.sqlite")
        path_goes_around_thorns(root / "detour.sqlite")
        upgrade_existing_web(root / "upgrade.sqlite")
    print("Spell walls, directional heat, Web ignition, movement costs, cover, and save upgrades passed.")
