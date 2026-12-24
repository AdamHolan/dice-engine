"""Exercise source-bound restraint, escape actions, and localized Web fire."""

import os
from pathlib import Path
import sqlite3
import sys
import tempfile
from unittest.mock import patch

import smoke

from clouds import position
from conditions import actor_view
from effect_identity import durable
from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def release(target, remains=False):
    return {"target": target, "still_restrained": remains}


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
    assert "released_holds" not in failed
    assert not failed["escaped"] and actor_view(save, "mage")["action_spent"]
    assert "already spent your action" in play(save, "blocked", "enemy-break-free", "", fail=True)
    spell_result(save, "hold", "enemy-turn", "")
    result = spell_result(save, "shoot", "shoot", "mage", 1, 19, 2)
    assert "hits" in result["message"] and actor_view(save, "mage")["restrained"]
    escaped, = spell_result(save, "escape", "enemy-break-free", "worker", 20)["details"]["hazard_events"]
    assert escaped["released_holds"] == [release("mage")]
    assert escaped["check"] == "str" and escaped["escaped"]
    assert actor_view(save, "mage")["movement_feet"] == 30 and not actor_view(save, "mage")["restrained"]
    assert [8, 4] in look(save)["difficult_cells"]


def paired_targets(save):
    start_caster(save, 5)
    for npc in ("mage", "ward"):
        run("npc-add", save, npc, npc.capitalize(), "Willowbank", "archmage", "99", "0", "0")
        run("npc-goal", save, npc, "hold")
    spell_result(save, "fight", "fight", "mage,ward", 19, 11, 1)
    position(save, "mage", 8, 4)
    position(save, "ward", 9, 4)


def entangle_cast_selects_multiple_targets(save):
    paired_targets(save)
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


def release_all_targets(save):
    paired_targets(save)
    spell_result(save, "roots", "cast", "entangle 8,4", 1, 1)
    assert holds(save) == [(0, 6)]
    for actor in ("mage", "ward"):
        spell_result(save, "struggle-" + actor, "enemy-turn", "", 1)
    ended = spell_result(save, "end", "end-concentration", "")
    event, = ended["details"]["hazard_events"]
    assert event["released_holds"] == [release("mage"), release("ward")]
    assert not any(actor_view(save, actor)["restrained"] for actor in ("mage", "ward"))
    replay(save, ended, "end-concentration", "")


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
    assert burned["released_holds"] == [release("mage")]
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
    assert released["released_holds"] == [release("mage")]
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
    burned, ended, lit, hit = result["details"]["hazard_events"]
    assert burned["released_holds"] == [release("mage")]
    assert all("released_holds" not in event for event in (ended, lit, hit))
    assert look(save)["concentration"] is None and look(save)["hazard_cells"] == [[15, 9]]
    # Burning Web reuses the held mask to track damage. It owns no restraints.
    spell_result(save, "wait-fire", "enemy-turn", "")
    spell_result(save, "pass-fire", "end-turn", "")
    expired, = spell_result(save, "expire-fire", "enemy-turn", "")["details"]["hazard_events"]
    assert expired["type"] == "expired" and expired["spell"] == "burning-web"
    assert "released_holds" not in expired


def release_with_concentration(save):
    start_caster(save, 5)
    add_mage(save, 8)
    spell_result(save, "roots", "cast", "entangle 8,4", 1)
    spell_result(save, "struggle", "enemy-turn", "", 1)
    assert actor_view(save, "mage")["restrained"]
    ended, = spell_result(save, "release", "end-concentration", "")["details"]["hazard_events"]
    assert ended["type"] == "concentration-ended" and ended["released_holds"] == [release("mage")]
    assert not actor_view(save, "mage")["restrained"] and look(save)["difficult_cells"] == []
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_cloud").fetchone() == (0,)


def overlapping_holds(save, recast=False):
    start_caster(save, 5)
    run("npc-add", save, "roots", "Root Caster", "Willowbank", "archmage", "99", "2" if recast else "1", "0")
    run("npc-add", save, "weaver", "Web Caster", "Willowbank", "archmage", "99", "1" if recast else "0", "0")
    for npc in ("roots", "weaver"):
        run("npc-goal", save, npc, "hold")
    spell_result(save, "fight", "fight", "roots,weaver", 1, 19, 11)
    position(save, "roots", 11, 4)
    position(save, "weaver", 12, 4)
    spell_result(save, "roots", "enemy-cast", "entangle 3,4", 1)
    if recast:
        return spell_result(save, "second-cast", "enemy-cast", "entangle 3,4", 1)
    return spell_result(save, "web", "enemy-cast", "web 3,4", 1, 20)


def two_sources_hold_one_creature(save):
    web = overlapping_holds(save)
    assert web["details"]["hazard_events"][-1]["trigger"] == "turn-start"
    assert [event["type"] for event in web["details"]["rule_events"]] == [
        "area-targets-selected", "saving-throw", "restraint-resolved",
    ]
    assert web["details"]["rule_events"][-1]["active"]
    freed, = spell_result(save, "first", "break-free", "roots", 20)["details"]["hazard_events"]
    assert freed["released_holds"] == [release("worker", True)]
    assert freed["spell"] == "entangle" and freed["escaped"] and actor_view(save, "worker")["restrained"]
    spell_result(save, "wait", "end-turn", "")
    spell_result(save, "roots-hold", "enemy-turn", "")
    spell_result(save, "weaver-holds", "enemy-turn", "")
    result = spell_result(save, "second", "break-free", "", 20)
    freed, = result["details"]["hazard_events"]
    assert freed["released_holds"] == [release("worker")]
    assert freed["caster"] == "weaver" and not actor_view(save, "worker")["restrained"]


def holds(save):
    with sqlite3.connect(save) as db:
        return db.execute("SELECT source,held FROM encounter_cloud ORDER BY source").fetchall()


def snapshot(save):
    with sqlite3.connect(save) as db:
        npcs = db.execute("SELECT * FROM npc_combatant ORDER BY id").fetchall()
    return durable(save), npcs


def replay(save, original, *args):
    before = snapshot(save)
    assert spell_result(save, original["id"], *args) == {**original, "replayed": True}
    assert snapshot(save) == before


def near_expiry(save):
    # Advance to the last live round. The engine crosses the deadline on end-turn.
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET seconds=(SELECT min(expires)-6 FROM encounter_cloud)")


def pass_casters(save, prefix):
    for actor in ("roots", "weaver"):
        result = spell_result(save, prefix + actor, "enemy-turn", "")
        assert "hazard_events" not in result["details"]


def reject_journal_insert(save, *args):
    with sqlite3.connect(save) as db:
        db.execute("CREATE TRIGGER reject_action BEFORE INSERT ON game_event "
                   "BEGIN SELECT RAISE(ABORT,'late journal failure'); END")
    before = snapshot(save)
    assert "late journal failure" in play(save, *args, fail=True)
    assert snapshot(save) == before
    with sqlite3.connect(save) as db:
        db.execute("DROP TRIGGER reject_action")


def staggered_expiry(save):
    overlapping_holds(save)
    assert holds(save) == [(1, 1), (2, 1)]
    near_expiry(save)
    reject_journal_insert(save, "expire", "end-turn", "")
    first = spell_result(save, "expire", "end-turn", "")
    ended, = first["details"]["hazard_events"]
    assert (ended["type"], ended["caster"], ended["spell"]) == ("expired", "roots", "entangle")
    assert ended["released_holds"] == [release("worker", True)]
    assert holds(save) == [(2, 1)]
    pass_casters(save, "wait-")
    assert actor_view(save, "worker")["restrained"]
    before = snapshot(save)
    assert "No area from that caster" in play(save, "gone", "break-free", "roots", "--dice", "20", fail=True)
    assert "beyond your remaining movement" in play(save, "stuck", "step", "2,4", fail=True)
    assert snapshot(save) == before
    near_expiry(save)
    second = spell_result(save, "last", "end-turn", "")
    ended, = second["details"]["hazard_events"]
    assert (ended["type"], ended["caster"], ended["spell"]) == ("expired", "weaver", "web")
    assert ended["released_holds"] == [release("worker")]
    pass_casters(save, "after-")
    assert holds(save) == [] and not actor_view(save, "worker")["restrained"]
    spell_result(save, "move", "step", "2,4")
    for original in (first, second):
        replay(save, original, "end-turn", "")


def same_spell_replacement(save):
    overlapping_holds(save, recast=True)
    spell_result(save, "wait", "end-turn", "")
    assert holds(save) == [(1, 1), (2, 1)]
    reject_journal_insert(save, "replace", "enemy-cast", "entangle 3,4", "--dice", "20")
    result = spell_result(save, "replace", "enemy-cast", "entangle 3,4", 20)
    ended, created, saved = result["details"]["hazard_events"]
    assert [event["type"] for event in (ended, created, saved)] == [
        "concentration-ended", "created", "restraint-save"]
    assert all(event["caster"] == "roots" and event["spell"] == "entangle" for event in (ended, created, saved))
    assert ended["released_holds"] == [release("worker", True)]
    assert saved["saved"] and not saved["restrained"]
    assert holds(save) == [(1, 0), (2, 1)] and actor_view(save, "worker")["restrained"]
    spell_result(save, "wait-weaver", "enemy-turn", "")
    escaped, = spell_result(save, "escape", "break-free", "weaver", 20)["details"]["hazard_events"]
    assert escaped["released_holds"] == [release("worker")]
    assert holds(save) == [(1, 0), (2, 0)] and not actor_view(save, "worker")["restrained"]
    replay(save, result, "enemy-cast", "entangle 3,4", 20)
    before = snapshot(save)
    error = play(save, "replace", "enemy-cast", "entangle 3,4", "--dice", "1", fail=True)
    assert "already belongs to a different action" in error and snapshot(save) == before


def simultaneous_expiry(save):
    # Seven casters each hold all eight seats. Releases exceed the original
    # hazard byte budget while each casting stays within the rule event limit.
    start_caster(save, 5)
    npcs = [f"mage{i}" + "x" * 28 for i in range(7)]
    for i, npc in enumerate(npcs):
        run("npc-add", save, npc, f"Mage{i}", "Willowbank", "archmage", "99", "1", "0")
        run("npc-goal", save, npc, "hold")
    spell_result(save, "fight", "fight", ",".join(npcs), 1, 19, 17, 15, 13, 11, 9, 7)
    for i, npc in enumerate(npcs):
        position(save, npc, 4 + i % 3, 4 + i // 3)
    for i in range(7):
        spell_result(save, f"cast{i}", "enemy-cast", "entangle 3,4", *([1] * 8))
    assert holds(save) == [(seat, 255) for seat in range(1, 8)]
    near_expiry(save)
    expired = spell_result(save, "expire", "end-turn", "")
    events = expired["details"]["hazard_events"]
    assert [event["caster"] for event in events] == npcs
    for i, event in enumerate(events):
        assert event["type"] == "expired"
        assert event["released_holds"] == [release(actor, i < 6) for actor in ("worker", *npcs)]
    assert holds(save) == [] and not actor_view(save, "worker")["restrained"]
    replay(save, expired, "end-turn", "")


def explicit_release(save):
    paired_targets(save)
    cast = spell_result(save, "roots", "cast", "entangle 8,4", 1, 20)
    ended = spell_result(save, "end", "end-concentration", "")
    return cast, ended


def check_explicit_release(root, baseline):
    # In resource turns the caster can immediately drop concentration.
    with patch.dict(os.environ):
        os.environ.pop("TREEDALE_TURN_MODE", None)
        save = root / "explicit.sqlite"
        cast, ended = explicit_release(save)
        replay(save, ended, "end-concentration", "")
        event, = ended["details"]["hazard_events"]
        assert event["released_holds"] == [release("mage")]  # Ward saved.
        if baseline:
            historical = root / "prior.sqlite"
            with patch.object(smoke, "BIN", baseline):
                old_cast, old_end = explicit_release(historical)
            replay(historical, old_end, "end-concentration", "")
            del event["released_holds"]
            assert (cast, ended) == (old_cast, old_end)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-restraint-") as directory:
        root = Path(directory)
        entangle_cast_and_escape(root / "entangle.sqlite")
        entangle_cast_selects_multiple_targets(root / "entangle-many.sqlite")
        release_all_targets(root / "release-all.sqlite")
        player_breaks_free(root / "player.sqlite")
        shove_into_web(root / "web.sqlite")
        successful_web_save_does_not_hold(root / "web-save.sqlite")
        fire_only_burns_hit_web_square(root / "burn.sqlite")
        forced_exit_releases_web(root / "push-out.sqlite")
        last_square_burn_ends_web(root / "last-square.sqlite")
        release_with_concentration(root / "release.sqlite")
        two_sources_hold_one_creature(root / "multiple.sqlite")
        staggered_expiry(root / "staggered.sqlite")
        same_spell_replacement(root / "recast.sqlite")
        simultaneous_expiry(root / "simultaneous.sqlite")
        check_explicit_release(root, Path(sys.argv[2]).resolve() if len(sys.argv) == 3 else None)
    print("Entangle, Web, selective release, expiry, replay, escape, concentration and localized fire passed.")
