"""Exercise source-bound restraint, escape actions, and localized Web fire."""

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


def entangle_cast_and_escape(save):
    start_caster(save, 5)
    add_mage(save, 8)
    result = spell_result(save, "entangle", "cast", "entangle 8,4", 1)
    created, caught = result["details"]["hazard_events"]
    assert created["spell"] == "entangle" and caught["save"] == "str" and caught["trigger"] == "cast"
    assert not caught["saved"] and actor_view(save, "mage")["movement_feet"] == 0
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert result["details"]["rule_events"][-1]["active"]
    result = spell_result(save, "fail", "enemy-break-free", "", 1)
    failed, = result["details"]["hazard_events"]
    assert not failed["escaped"] and actor_view(save, "mage")["action_spent"]
    assert "already spent your action" in play(save, "blocked", "enemy-break-free", "", fail=True)
    spell_result(save, "hold", "enemy-turn", "")
    result = spell_result(save, "shoot", "shoot", "mage", 1, 19, 2)
    assert "hits" in result["message"] and actor_view(save, "mage")["restrained"]
    escaped, = spell_result(save, "escape", "enemy-break-free", "worker", 20)["details"]["hazard_events"]
    assert escaped["check"] == "str" and escaped["escaped"]
    assert actor_view(save, "mage")["movement_feet"] == 30 and not actor_view(save, "mage")["restrained"]
    assert [8, 4] in look(save)["difficult_cells"]


def entangle_cast_selects_multiple_targets(save):
    start_caster(save, 5)
    for npc in ("mage", "ward"):
        run("npc-add", save, npc, npc.capitalize(), "Willowbank", "archmage", "99", "0", "0")
        run("npc-goal", save, npc, "hold")
    spell_result(save, "fight", "fight", "mage,ward", 19, 11, 1)
    position(save, "mage", 8, 4)
    position(save, "ward", 9, 4)
    result = spell_result(save, "roots", "cast", "entangle 8,4", 1, 20)
    created, mage_hit, ward_hit = result["details"]["hazard_events"]
    assert created["spell"] == "entangle"
    assert [(hit["target"], hit["saved"], hit["restrained"])
            for hit in (mage_hit, ward_hit)] == [("mage", False, True), ("ward", True, False)]
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
        "saving-throw", "restraint-resolved",
    ]
    assert result["details"]["rule_events"][0]["count"] == 2
    assert actor_view(save, "mage")["restrained"] and not actor_view(save, "ward")["restrained"]


def player_breaks_free(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 10, 4)
    roots = spell_result(save, "roots", "enemy-cast", "entangle 3,4", 1)
    assert [event["type"] for event in roots["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert roots["details"]["rule_events"][-1]["active"]
    assert actor_view(save, "worker")["restrained"]
    assert "beyond your remaining movement" in play(save, "stuck", "step", "2,4", fail=True)
    result = spell_result(save, "break", "break-free", "mage", 20)
    assert result["details"]["hazard_events"][0]["escaped"]
    spell_result(save, "move", "step", "2,4")
    worker = actor_view(save, "worker")
    assert worker["action_spent"] and worker["movement_feet"] == 25 and not worker["restrained"]


def shove_into_web(save):
    start_caster(save, 5)
    add_mage(save, 6)
    result = spell_result(save, "web", "cast", "web 7,4")
    assert [event["type"] for event in result["details"]["hazard_events"]] == ["created"]
    assert [7, 4] in look(save)["lightly_obscured_cells"] and look(save)["cloud_cells"] == []
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "5,4")
    result = spell_result(save, "shove", "shove", "mage", 20, 1, 1)
    caught, = result["details"]["hazard_events"]
    assert caught["trigger"] == "entry" and caught["save"] == "dex" and not caught["saved"]
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert result["details"]["rule_events"][-1]["applied"]
    assert result["details"]["forced_moves"][0]["to"] == [7, 4]
    assert actor_view(save, "mage")["restrained"] and actor_view(save, "mage")["visible_to_player"]
    spell_result(save, "pass", "end-turn", "")
    result = spell_result(save, "escape", "enemy-break-free", "", 20)
    assert result["details"]["hazard_events"][0]["escaped"]
    assert actor_view(save, "mage")["action_spent"] and actor_view(save, "mage")["movement_feet"] == 30
    run("npc-goal", save, "mage", "hunt")
    spell_result(save, "walk-away", "enemy-turn", "")
    assert actor_view(save, "mage")["x"] == 6 and not actor_view(save, "mage")["restrained"]


def successful_web_save_does_not_hold(save):
    start_caster(save, 5)
    add_mage(save, 6)
    spell_result(save, "web", "cast", "web 7,4")
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "5,4")
    result = spell_result(save, "shove", "shove", "mage", 20, 1, 20)
    caught, = result["details"]["hazard_events"]
    assert caught["trigger"] == "entry" and caught["saved"] and not caught["restrained"]
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert not result["details"]["rule_events"][-1]["active"]
    assert not actor_view(save, "mage")["restrained"]


def fire_only_burns_hit_web_square(save):
    start_caster(save, 5)
    add_mage(save, 9)
    result = spell_result(save, "web", "cast", "web 8,4", 1)
    assert result["details"]["hazard_events"][1]["trigger"] == "turn-start"
    assert [event["type"] for event in result["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert actor_view(save, "mage")["restrained"]
    spell_result(save, "struggle", "enemy-turn", "", 1)
    result = spell_result(save, "fire", "cast", "fireball 10,4", *([1] * 8), 20, 1, 2, 2)
    burned, lit, damage = result["details"]["hazard_events"]
    assert burned["type"] == "web-burned" and burned["square"] == [9, 4]
    assert lit["spell"] == damage["spell"] == "burning-web"
    assert damage["trigger"] == "turn-start" and damage["damage"] == 4
    view = look(save)
    assert [9, 4] not in view["difficult_cells"] and [8, 4] in view["difficult_cells"]
    assert not actor_view(save, "mage")["restrained"] and view["concentration"] == "Web"
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "end-focus", "end-concentration", "")
    assert look(save)["lightly_obscured_cells"] == [] and [9, 4] in look(save)["hazard_cells"]


def forced_exit_releases_web(save):
    start_caster(save, 5)
    add_mage(save, 10)
    spell_result(save, "web", "cast", "web 7,4", 1)
    spell_result(save, "struggle", "enemy-turn", "", 1)
    spell_result(save, "approach", "step", "7,4", 20)
    result = spell_result(save, "push-out", "cast", "thunderwave 15,4", 1, 1, 1)
    released, = result["details"]["hazard_events"]
    assert released["type"] == "left-web" and released["target"] == "mage"
    assert result["details"]["forced_moves"][0]["to"] == [12, 4]
    assert not actor_view(save, "mage")["restrained"] and look(save)["concentration"] == "Web"


def last_square_burn_ends_web(save):
    start_caster(save, 5)
    add_mage(save, 15)
    position(save, "mage", 15, 9)
    spell_result(save, "web", "cast", "web 15,9", 1)
    spell_result(save, "struggle", "enemy-turn", "", 1)
    result = spell_result(save, "fire", "cast", "fireball 15,9", *([1] * 8), 1, 20, 2, 2)
    assert [item["type"] for item in result["details"]["hazard_events"]] == [
        "web-burned", "burned-away", "created", "damage",
    ]
    assert look(save)["concentration"] is None and look(save)["hazard_cells"] == [[15, 9]]


def release_with_concentration(save):
    start_caster(save, 5)
    add_mage(save, 8)
    spell_result(save, "roots", "cast", "entangle 8,4", 1)
    spell_result(save, "struggle", "enemy-turn", "", 1)
    assert actor_view(save, "mage")["restrained"]
    spell_result(save, "release", "end-concentration", "")
    assert not actor_view(save, "mage")["restrained"] and look(save)["difficult_cells"] == []
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_cloud").fetchone() == (0,)


def two_sources_hold_one_creature(save):
    start_caster(save, 5)
    run("npc-add", save, "roots", "Root Caster", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "weaver", "Web Caster", "Willowbank", "archmage", "99", "0", "0")
    for npc in ("roots", "weaver"):
        run("npc-goal", save, npc, "hold")
    spell_result(save, "fight", "fight", "roots,weaver", 1, 19, 11)
    position(save, "roots", 11, 4)
    position(save, "weaver", 12, 4)
    spell_result(save, "roots", "enemy-cast", "entangle 3,4", 1)
    web = spell_result(save, "web", "enemy-cast", "web 3,4", 1, 20)
    assert web["details"]["hazard_events"][-1]["trigger"] == "turn-start"
    assert [event["type"] for event in web["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert web["details"]["rule_events"][-1]["active"]
    freed, = spell_result(save, "first", "break-free", "roots", 20)["details"]["hazard_events"]
    assert freed["spell"] == "entangle" and freed["escaped"] and actor_view(save, "worker")["restrained"]
    spell_result(save, "wait", "end-turn", "")
    spell_result(save, "roots-hold", "enemy-turn", "")
    spell_result(save, "weaver-holds", "enemy-turn", "")
    result = spell_result(save, "second", "break-free", "", 20)
    freed, = result["details"]["hazard_events"]
    assert freed["caster"] == "weaver" and not actor_view(save, "worker")["restrained"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-restraint-") as directory:
        root = Path(directory)
        entangle_cast_and_escape(root / "entangle.sqlite")
        entangle_cast_selects_multiple_targets(root / "entangle-many.sqlite")
        player_breaks_free(root / "player.sqlite")
        shove_into_web(root / "web.sqlite")
        successful_web_save_does_not_hold(root / "web-save.sqlite")
        fire_only_burns_hit_web_square(root / "burn.sqlite")
        forced_exit_releases_web(root / "push-out.sqlite")
        last_square_burn_ends_web(root / "last-square.sqlite")
        release_with_concentration(root / "release.sqlite")
        two_sources_hold_one_creature(root / "multiple.sqlite")
    print("Entangle, Web entry, escape actions, concentration cleanup, and localized Web fire passed.")
