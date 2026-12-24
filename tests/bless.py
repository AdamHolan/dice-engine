"""Each action opens a disposable campaign in a fresh native process."""

import json
import os
from pathlib import Path
import sqlite3
import tempfile
from unittest.mock import patch

from clouds import position
from direct_save_riders import roll_sides
from effect_identity import durable
from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


PLAYER = {"kind": "player", "id": "worker"}
OAK = {"kind": "npc", "id": "oak"}


def link(save):
    with sqlite3.connect(save) as db:
        if not db.execute("SELECT 1 FROM sqlite_schema WHERE name='encounter_bless'").fetchone():
            return None
        return db.execute("SELECT origin_cast_id FROM encounter_bless").fetchall()


def snapshot(save):
    return durable(save), link(save)


def replay(save, result, *request):
    before = snapshot(save)
    assert spell_result(save, result["id"], *request) == {**result, "replayed": True}
    assert snapshot(save) == before


def reject(save, reason, *args, command="retry"):
    before = snapshot(save)
    error = play(save, command, *args, fail=True)
    assert reason in error, error
    assert snapshot(save) == before


def contribution(result, origin, domain, natural, face, index=1, roller=PLAYER):
    event, = result["details"]["roll_modifiers"]
    assert event == {"origin_cast_id": origin, "spell": "bless", "roller": roller, "domain": domain,
                     "natural": natural, "die_index": index, "sides": 4, "face": face, "adjustment": face}
    assert result["rolls"][index] == {"sides": 4, "face": face}


def thresholds(save):
    start_caster(save, 5)
    assert "bless" in look(save)["prepared_spells"]
    reject(save, "active encounter", "cast", "bless")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 4, 4)
    assert link(save) is None
    # Fail the journal append after payment, encounter and source writes.
    with sqlite3.connect(save) as db:
        db.execute("CREATE TRIGGER late BEFORE INSERT ON game_event WHEN NEW.id='retry' "
                   "BEGIN SELECT RAISE(ABORT,'late failure'); END")
    reject(save, "late failure", "cast", "bless self")
    with sqlite3.connect(save) as db:
        db.execute("DROP TRIGGER late")
    cast = spell_result(save, "retry", "cast", "bless self")
    start = cast["details"]["seconds"]
    assert cast["details"]["bless"] == {
        "status": "applied", "origin_cast_id": "retry", "caster": "worker", "level": 1,
        "applied_at": start, "expires": start + 60, "recipients": [PLAYER]}
    assert cast["details"]["spell_slot_deltas"] == [-1] + [0] * 8
    assert look(save)["concentration"] == "Bless" and link(save) == [("retry",)]
    replay(save, cast, "cast", "bless self")
    assert "action" in play(save, "twice", "attack", "mage", fail=True)
    spell_result(save, "pass", "end-turn", "")
    mock = spell_result(save, "mock", "enemy-cast", "vicious-mockery", 13, 3)
    contribution(mock, "retry", "save", 13, 3)
    wisdom = mock["details"]["spell_save"]
    assert wisdom["saved"] and wisdom["total"] == wisdom["dc"] == 17
    assert roll_sides(mock) == [20, 4]

    for faces, error in [(("7",), "Missing a manual d4"), (("7", "5"), "d4"),
                         (("7", "3"), "Missing a manual d6")]:
        reject(save, error, "attack", "mage", "--dice", *faces, command="hit")
    hit = spell_result(save, "hit", "attack", "mage", 7, 3, 2)
    contribution(hit, "retry", "attack", 7, 3)
    attack = hit["details"]["weapon_attack"]
    assert attack["hit"] and attack["attack_total"] == attack["target_ac"] == 15
    assert roll_sides(hit) == [20, 4, 6] and attack["damage"] == 4
    spell_result(save, "pass2", "end-turn", "")
    broken = spell_result(save, "loss", "enemy-cast", "magic-missile", 1, 1, 1, 1, 1)
    contribution(broken, "retry", "save", 1, 1, index=4)
    assert roll_sides(broken) == [4, 4, 4, 20, 4]
    assert broken["details"]["bless_ended"] == {"origin_cast_id": "retry"}
    assert not look(save)["concentration"] and link(save) == []
    miss = spell_result(save, "miss", "attack", "mage", 7)
    assert not miss["details"]["weapon_attack"]["hit"] and "roll_modifiers" not in miss["details"]
    replay(save, cast, "cast", "bless self")
    replay(save, mock, "enemy-cast", "vicious-mockery", 13, 3)
    replay(save, hit, "attack", "mage", 7, 3, 2)
    replay(save, broken, "enemy-cast", "magic-missile", 1, 1, 1, 1, 1)


def allies(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    for ally in ("oak", "ash", "elm"):
        run("npc-add", save, ally, ally.title(), "Willowbank", "guard")
        run("npc-side", save, ally, "party")
    spell_result(save, "fight", "fight", "oak,ash,elm,mage", 19, 12, 8, 5, 1)
    for ally, x, y in [("oak", 4, 4), ("ash", 4, 5), ("elm", 10, 4), ("mage", 5, 4)]:
        position(save, ally, x, y)
    for name, reason in [("bless self,worker", "Duplicate"), ("bless mage", "allies"),
                         ("bless self,", "target IDs"), ("bless@10", "through bless@9"),
                         ("bless@9", "slots"), ("bless elm", "30 feet"),
                         ("bless self,oak,ash,elm", "up to 3")]:
        reject(save, reason, "cast", name)
    position(save, "elm", 9, 4)
    place(save, 7, 4, "wall")
    reject(save, "clear path", "cast", "bless elm")
    place(save, 7, 4, "clear")
    request = "bless@2 self,oak,ash,elm"
    result = spell_result(save, "retry", "cast", request)
    assert result["details"]["bless"]["recipients"] == [
        PLAYER, OAK, {"kind": "npc", "id": "ash"}, {"kind": "npc", "id": "elm"}]
    assert result["details"]["spell_slot_deltas"] == [0, -1] + [0] * 7
    attack = spell_result(save, "oak-turn", "enemy-turn", "", 9, 3, 2)
    contribution(attack, "retry", "attack", 9, 3, roller=OAK)
    assert attack["details"]["melee"]["attack_total"] == 15
    replay(save, attack, "enemy-turn", "", 9, 3, 2)


def typed_recipients(save):
    # Player and ally share the same ID. Only the explicitly named NPC gets a die.
    start_caster(save, 17)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "worker", "Ally", "Willowbank", "guard")
    run("npc-side", save, "worker", "party")
    spell_result(save, "fight", "fight", "mage,worker", 19, 11, 1)
    position(save, "mage", 9, 4)
    position(save, "worker", 3, 5)
    origin = "x" * 63
    ally = {"kind": "npc", "id": "worker"}
    cast = spell_result(save, origin, "cast", "bless@9 npc:worker")
    assert cast["details"]["bless"]["recipients"] == [ally]
    assert cast["details"]["spell_slot_deltas"] == [0] * 8 + [-1]
    request = ("npc-cast", "acid-splash player:worker,npc:worker", 20, 14, 2)
    result = spell_result(save, "splash", *request)
    assert roll_sides(result) == [20, 20, 4]
    contribution(result, origin, "save", 14, 2, index=2, roller=ally)
    replay(save, result, *request)


def replace(save):
    start_caster(save, 5)
    add_mage(save, 9)
    cast = spell_result(save, "first", "cast", "bless")
    spell_result(save, "hold", "enemy-turn", "")
    second = spell_result(save, "second", "cast", "bless@2")
    assert second["details"]["bless_ended"]["origin_cast_id"] == "first"
    assert link(save) == [("second",)]
    replay(save, cast, "cast", "bless")
    spell_result(save, "hold2", "enemy-turn", "")
    rays = spell_result(save, "ray", "cast", "scorching-ray mage", 1, 1, 1, 2, 1, 3)
    assert [(r["origin_cast_id"], r["die_index"], r["face"]) for r in rays["details"]["roll_modifiers"]] == [
        ("second", 1, 1), ("second", 3, 2), ("second", 5, 3)]
    spell_result(save, "hold3", "enemy-turn", "")
    auto = spell_result(save, "auto", "cast", "magic-missile mage", 1, 1, 1)
    assert roll_sides(auto) == [4, 4, 4] and "roll_modifiers" not in auto["details"]
    spell_result(save, "hold4", "enemy-turn", "")
    dropped = spell_result(save, "drop", "end-concentration", "")
    assert dropped["details"]["bless_ended"]["origin_cast_id"] == "second" and link(save) == []


def expire(save):
    start_caster(save, 5)
    add_mage(save, 9)
    cast = spell_result(save, "lasting", "cast", "bless")
    for turn in range(10):
        if turn == 9:
            last = spell_result(save, "last", "cast", "fire-bolt mage", 1, 4)
            contribution(last, "lasting", "attack", 1, 4)
        elif turn:
            spell_result(save, f"pass{turn}", "end-turn", "")
        tick = spell_result(save, f"hold{turn}", "enemy-turn", "")
        if turn < 9:
            assert look(save)["concentration"] == "Bless"
    assert tick["details"]["seconds"] == cast["details"]["bless"]["expires"]
    assert tick["details"]["bless_ended"]["origin_cast_id"] == "lasting" and link(save) == []
    after = spell_result(save, "after", "cast", "fire-bolt mage", 1)
    assert "roll_modifiers" not in after["details"]
    replay(save, tick, "enemy-turn", "")


def interrupted(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "1")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 6, 4)
    stopped = spell_result(save, "stop", "cast", "bless")
    assert stopped["details"]["bless"]["status"] == "countered"
    assert "expires" not in stopped["details"]["bless"]
    assert stopped["details"]["first_level_slot_delta"] == -1
    assert not link(save) and not look(save)["concentration"]
    replay(save, stopped, "cast", "bless")
    spell_result(save, "mock", "enemy-cast", "vicious-mockery", 20)
    spell_result(save, "live", "cast", "bless")
    # First two rays hit. Only the first forces concentration. The third misses.
    request = ("enemy-cast", "scorching-ray", 15, 1, 1, 1, 1, 15, 1, 1, 1)
    result = spell_result(save, "many", *request)
    contribution(result, "live", "save", 1, 1, index=4)
    assert roll_sides(result) == [20, 6, 6, 20, 4, 20, 6, 6, 20]
    assert link(save) == []
    replay(save, result, *request)


def saved_source(save):
    start_caster(save, 5)
    add_mage(save, 9)
    spell_result(save, "source", "cast", "bless")
    with sqlite3.connect(save) as db:
        original, = db.execute("SELECT details FROM game_event WHERE id='source'").fetchone()
    for change in ({"origin_cast_id": "other"}, {"expires": 1}, {"level": 0}, {"status": "countered"},
                   {"recipients": []}, {"recipients": [PLAYER, PLAYER]}, {"recipients": [OAK]},
                   {"recipients": [{"kind": "npc", "id": "worker"}]}):
        details = json.loads(original)
        details["bless"].update(change)
        with sqlite3.connect(save) as db:
            db.execute("UPDATE game_event SET details=? WHERE id='source'", (json.dumps(details),))
        reject(save, "Duplicate" if change.get("recipients") == [PLAYER, PLAYER] else "Invalid saved Bless",
               "enemy-turn")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE game_event SET details=? WHERE id='source'", (original,))
        db.execute("UPDATE encounter_bless SET origin_cast_id='fight'")
    reject(save, "Invalid saved Bless", "enemy-turn")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_bless SET origin_cast_id='source'")
        db.execute("UPDATE play_state SET concentration_kind=1, concentration_until=seconds+60")
    reject(save, "Conflicting concentration", "enemy-turn")


def finish(save):
    start_caster(save, 5)
    run("npc-add", save, "rat", "Mouse", "Willowbank", "giant-rat")
    spell_result(save, "fight", "fight", "rat", 19, 1)
    position(save, "rat", 5, 4)
    spell_result(save, "source", "cast", "bless")
    spell_result(save, "hold", "enemy-turn", "")
    win = spell_result(save, "win", "cast", "magic-missile rat", 4, 4, 4)
    assert win["details"]["bless_ended"] == {"origin_cast_id": "source"}
    assert not look(save)["concentration"] and link(save) == []
    with sqlite3.connect(save) as db:
        assert not db.execute("SELECT * FROM encounter").fetchall()
        assert not db.execute("PRAGMA foreign_key_check").fetchall()


def main():
    with tempfile.TemporaryDirectory(prefix="treedale-bless-") as directory, patch.dict(os.environ):
        root = Path(directory)
        os.environ.pop("TREEDALE_TURN_MODE", None)
        thresholds(root / "thresholds.sqlite")
        os.environ["TREEDALE_TURN_MODE"] = "classic"
        allies(root / "allies.sqlite")
        typed_recipients(root / "typed.sqlite")
        replace(root / "replace.sqlite")
        expire(root / "expiry.sqlite")
        interrupted(root / "interrupted.sqlite")
        saved_source(root / "saved.sqlite")
        finish(root / "win.sqlite")
    print("Bless cast identity, reloads, scoped d4s, cleanup, rollback and replay passed.")


if __name__ == "__main__":
    main()
