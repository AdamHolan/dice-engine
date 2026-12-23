"""Check combat Polymorph through saved turns and deterministic roll receipts."""

from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


PLAYER = {"kind": "player", "id": "worker"}
GUARD = {"kind": "npc", "id": "guard"}
MAGE = {"kind": "npc", "id": "mage"}


def saved_seats(save):
    with sqlite3.connect(save) as db:
        return db.execute(
            "SELECT seat,npc_id,initiative FROM encounter_fighter ORDER BY seat"
        ).fetchall()


def player_hp(save):
    with sqlite3.connect(save) as db:
        return db.execute("SELECT hp FROM play_state").fetchone()[0]


def form_event(result, event_type, actor, source, slug, *, overflow=0):
    events = result["details"]["form_events"]
    event, = [event for event in events if event["type"] == event_type]
    assert event["actor"] == actor and event["source"] == source
    assert event["form"] == slug and event["overflow"] == overflow
    return event


def replay(save, turn_id, action, target, original, *faces):
    result = spell_result(save, turn_id, action, target, *faces)
    assert result["replayed"] and result["details"] == original["details"]
    assert result["rolls"] == original["rolls"]


def player_wolf_expires(save):
    start_caster(save, 7)
    run("npc-add", save, "guard", "Watch Guard", "Willowbank", "guard")
    run("npc-defense", save, "guard", "piercing", "resistance")
    spell_result(save, "fight", "fight", "guard", 19, 1)
    position(save, "guard", 4, 4)
    seats = saved_seats(save)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=6")
        clock, = db.execute("SELECT seconds FROM play_state").fetchone()
    assert "AC 12" in run("look", save)
    before = look(save)["spell_slots"][3]

    cast = spell_result(save, "wolf", "cast", "polymorph self wolf")
    started = form_event(cast, "form-applied", PLAYER, PLAYER, "wolf")
    assert started["hp"] == 11 and cast["rolls"] == []
    assert cast["details"]["spell_slot_deltas"][3] == -1
    player = actor_view(save, "worker")
    assert player["kind"] == "player" and player["name"] == "Reed"
    assert (player["seat"], player["initiative"]) == (seats[0][0], seats[0][2])
    wolf = player["form"]
    assert (wolf["slug"], wolf["name"], wolf["hp"], wolf["max_hp"]) == ("wolf", "Wolf", 11, 11)
    assert (wolf["speed_feet"], wolf["armor_class"], wolf["expires_at"]) == (40, 13, clock + 3600)
    assert player_hp(save) == 6 and saved_seats(save) == seats

    # A total of 12 hits Reed's base AC but misses the Wolf.
    miss = spell_result(save, "miss-wolf", "npc-melee", "player:worker", 9)
    assert miss["details"]["melee"]["attack_total"] == 12 and not miss["details"]["melee"]["hit"]
    spell_result(save, "wolf-waits", "end-turn", "")
    hit = spell_result(save, "hit-wolf", "npc-melee", "player:worker", 19, 2, 20)
    assert hit["details"]["melee"]["damage"] == 3
    assert hit["details"]["hp_delta"] == 0 and player_hp(save) == 6
    assert actor_view(save, "worker")["form"]["hp"] == 8

    position(save, "guard", 12, 4)
    assert actor_view(save, "worker")["movement_feet"] == 40
    spell_result(save, "run", "step", "11,4")
    moved = actor_view(save, "worker")
    assert (moved["x"], moved["y"], moved["movement_feet"]) == (11, 4, 0)
    bite = spell_result(save, "bite", "attack", "npc:guard", 15, 1, 2, 1)
    assert [roll["sides"] for roll in bite["rolls"]] == [20, 4, 4, 20]
    assert bite["details"]["melee"]["source"] == PLAYER
    assert bite["details"]["melee"]["attack_total"] == 19 and bite["details"]["melee"]["damage"] == 2
    assert "HP 9/11" in run("npc", save, "guard")
    assert actor_view(save, "guard")["prone"]

    # The next complete round advances the clock across the stored deadline.
    position(save, "guard", 15, 4)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET seconds=?", (wolf["expires_at"] - 6,))
    assert actor_view(save, "worker")["form"]["hp"] == 8
    expired = spell_result(save, "expires", "npc-turn", "")
    form_event(expired, "form-expired", PLAYER, PLAYER, "wolf")
    assert not actor_view(save, "worker").get("form")
    assert actor_view(save, "worker")["movement_feet"] == 30
    assert "AC 12" in run("look", save) and player_hp(save) == 6
    assert look(save)["concentration"] is None and saved_seats(save) == seats

    replay(save, "expires", "npc-turn", "", expired)
    replay(save, "wolf", "cast", "polymorph self wolf", cast)
    assert not actor_view(save, "worker").get("form") and look(save)["spell_slots"][3] == before - 1


def concentration_break_interrupts_form_movement(save):
    start_caster(save, 7)
    run("npc-add", save, "guard", "Watch Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "guard", 19, 1)
    position(save, "guard", 4, 4)
    spell_result(save, "wolf", "cast", "polymorph self wolf")
    spell_result(save, "guard-misses", "npc-melee", "player:worker", 1)
    own_hp = player_hp(save)

    # The opportunity attack hits the form and breaks its caster's concentration.
    # The same move must now finish using the original actor's remaining pace.
    # With a roll of 8, the Wolf fails DC 10 but Reed would save.
    result = spell_result(save, "leave-reach", "step", "11,4", 19, 1, 8)
    lost = form_event(result, "form-concentration-ended", PLAYER, PLAYER, "wolf")
    assert lost["hp"] == 9 and player_hp(save) == own_hp
    player = actor_view(save, "worker")
    assert not player.get("form") and player["x"] <= 9 and player["movement_feet"] == 0
    replay(save, "leave-reach", "step", "11,4", result, 19, 1, 8)
    assert actor_view(save, "worker") == player


def guard_form_carries_excess(save):
    start_caster(save, 7)
    run("npc-add", save, "guard", "Watch Guard", "Willowbank", "guard", "8", "0", "0")
    run("npc-defense", save, "guard", "force", "immunity")
    spell_result(save, "fight", "fight", "guard", 19, 1)
    position(save, "guard", 4, 4)
    seats = saved_seats(save)
    slots = look(save)["spell_slots"][3]

    # The guard's CR allows a Giant Rat and rejects a Wolf before slot expenditure.
    play(save, "oversized", "cast", "polymorph npc:guard wolf", fail=True)
    assert look(save)["spell_slots"][3] == slots
    cast = spell_result(save, "rat", "cast", "polymorph npc:guard giant-rat", 1)
    form_event(cast, "form-applied", GUARD, PLAYER, "giant-rat")
    guard = actor_view(save, "guard")
    assert guard["kind"] == "npc" and guard["name"] == "Watch Guard" and guard["current"]
    assert (guard["seat"], guard["initiative"]) == (seats[1][0], seats[1][2])
    assert (guard["form"]["hp"], guard["form"]["armor_class"]) == (7, 12)
    assert saved_seats(save) == seats

    bite = spell_result(save, "rat-bite", "npc-melee", "player:worker", 9, 2, 20)
    assert [roll["sides"] for roll in bite["rolls"]] == [20, 4, 20]
    assert bite["details"]["melee"]["source"] == GUARD
    assert bite["details"]["melee"]["attack_total"] == 13 and bite["details"]["melee"]["damage"] == 4

    missile = "magic-missile npc:guard"
    spell_result(save, "damage-form", "cast", missile, 1, 1, 1)
    assert actor_view(save, "guard")["form"]["hp"] == 1
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT hp FROM npc_combatant WHERE id='guard'").fetchone() == (8,)
    spell_result(save, "guard-misses", "npc-melee", "player:worker", 1)

    broken = spell_result(save, "overflow", "cast", missile, 1, 1, 1)
    form_event(broken, "form-depleted", GUARD, PLAYER, "giant-rat", overflow=5)
    assert not actor_view(save, "guard").get("form")
    assert "HP 3/11" in run("npc", save, "guard")
    assert look(save)["concentration"] is None and saved_seats(save) == seats
    replay(save, "overflow", "cast", missile, broken, 1, 1, 1)
    assert "HP 3/11" in run("npc", save, "guard")

    spell_result(save, "restored-guard-misses", "npc-melee", "player:worker", 1)
    spell_result(save, "restored-immunity", "cast", missile, 1, 1, 1)
    assert "HP 3/11" in run("npc", save, "guard")


def npc_polymorphs_player(save, faces, overflow):
    start_caster(save, 7)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    seats = saved_seats(save)
    with sqlite3.connect(save) as db:
        db.execute("UPDATE play_state SET hp=6")
    request = "polymorph player:worker wolf"
    _, before = run("npc", save, "mage").split("Level 4 slots: ", 1)
    fourth_level = int(before.splitlines()[0])
    saved = spell_result(save, "save-against-wolf", "npc-cast", request, 20)
    assert [roll["sides"] for roll in saved["rolls"]] == [20]
    assert not actor_view(save, "worker").get("form")
    assert f"Level 4 slots: {fourth_level - 1}\n" in run("npc", save, "mage")
    spell_result(save, "pass-after-save", "end-turn", "")

    cast = spell_result(save, "mage-wolf", "npc-cast", request, 1)
    form_event(cast, "form-applied", PLAYER, MAGE, "wolf")
    assert actor_view(save, "worker")["form"]["hp"] == 11
    play(save, "wolf-cannot-cast", "cast", "magic-missile npc:mage", fail=True)
    play(save, "wolf-cannot-use-bow", "shoot", "npc:mage", fail=True)

    spell_result(save, "pass", "end-turn", "")
    broken = spell_result(save, "mage-missile", "npc-cast", "magic-missile", *faces)
    form_event(broken, "form-depleted", PLAYER, MAGE, "wolf", overflow=overflow)
    assert broken["details"]["hp_delta"] == -overflow and player_hp(save) == 6 - overflow
    assert not actor_view(save, "worker").get("form") and saved_seats(save) == seats
    replay(save, "mage-missile", "npc-cast", "magic-missile", broken, *faces)
    assert player_hp(save) == 6 - overflow


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-forms-") as directory:
        root = Path(directory)
        player_wolf_expires(root / "expiry.sqlite")
        concentration_break_interrupts_form_movement(root / "interrupted-movement.sqlite")
        guard_form_carries_excess(root / "guard-overflow.sqlite")
        npc_polymorphs_player(root / "player-zero.sqlite", (2, 3, 3), 0)
        npc_polymorphs_player(root / "player-overflow.sqlite", (4, 4, 4), 4)
    print("Temporary forms, initiative, movement, attacks, expiry, overflow, and replay passed.")
