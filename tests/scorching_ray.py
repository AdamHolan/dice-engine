"""Exercise a single slot paying for independently resolved spell attacks."""

from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from smoke import PACK, run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def setup_targets(save, names, hp=99):
    for name in names:
        run("npc-add", save, name, name, "Willowbank", "archmage", str(hp), "0", "0")
        run("npc-goal", save, name, "hold")
    spell_result(save, "fight", "fight", ",".join(names), 19, *([1] * len(names)))
    for i, name in enumerate(names):
        position(save, name, 8 + i, 4)


def book_and_split(save, compare=True):
    start_caster(save, 3)
    assert "scorching-ray" in look(save)["prepared_spells"]
    assert "independently targeted fire attacks" in run("spell", PACK, "scorching-ray")
    play(save, "unprepare", "unprepare-spell", "scorching-ray")
    assert "scorching-ray" not in look(save)["prepared_spells"]
    play(save, "prepare", "prepare-spell", "scorching-ray")
    setup_targets(save, ["oak", "pine"])
    run("npc-defense", save, "oak", "fire", "resistance")
    slots = look(save)["spell_slots"]
    assert "exactly 3" in play(save, "wrong-count", "cast", "scorching-ray oak,pine", fail=True)
    assert "not active" in play(save, "wrong-target", "cast", "scorching-ray oak,ash,pine", fail=True)
    before_malformed = look(save)
    with sqlite3.connect(save) as db:
        journal_before_malformed = db.execute("SELECT count(*) FROM game_event").fetchone()
    for command_id, declaration in (("empty-middle", "scorching-ray oak,,pine"),
                                    ("empty-tail", "scorching-ray oak,pine,"),
                                    ("empty-head", "scorching-ray ,oak,pine")):
        assert play(save, command_id, "cast", declaration, fail=True)
        assert look(save) == before_malformed
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT count(*) FROM game_event").fetchone() == journal_before_malformed
    target = "scorching-ray oak, pine,oak"
    assert "Missing a manual d20" in play(save, "split", "cast", target, "--dice", "15", "2", "4", fail=True)
    assert look(save)["spell_slots"] == slots
    faces = (15, 2, 4, 20, 1, 2, 3, 4, 1)
    result = spell_result(save, "split", "cast", target, *faces)
    attacks = result["details"]["spell_attacks"]
    assert attacks["caster"] == "worker"
    assert attacks["source"] == {"kind": "player", "id": "worker"}
    assert attacks["slot_level"] == 2 and attacks["attack_count"] == 3
    assert attacks["candidates"] == [
        {"target": {"kind": "npc", "id": "oak"}, "decision": "selected", "result_index": 0},
        {"target": {"kind": "npc", "id": "pine"}, "decision": "selected", "result_index": 1},
        {"target": {"kind": "npc", "id": "oak"}, "decision": "selected", "result_index": 2},
    ]
    assert [ray["target_ref"] for ray in attacks["attacks"]] == [
        {"kind": "npc", "id": "oak"}, {"kind": "npc", "id": "pine"}, {"kind": "npc", "id": "oak"},
    ]
    assert [(ray["target"], ray["hit"], ray["critical"], ray["damage"]) for ray in attacks["attacks"]] == [
        ("oak", True, False, 3), ("pine", True, True, 10), ("oak", False, False, 0),
    ]
    assert [ray["natural"] for ray in attacks["attacks"]] == [15, 20, 1]
    assert result["details"]["event_ownership"] == [
        {"parent": {"collection": "spell_attacks", "index": 0},
         "child": {"collection": "spell_attack_targets", "index": 0}},
        {"parent": {"collection": "spell_attacks", "index": 0},
         "child": {"collection": "spell_attack_targets", "index": 1}},
        {"parent": {"collection": "spell_attacks", "index": 0},
         "child": {"collection": "spell_attack_targets", "index": 2}},
    ]
    assert all(ray["attack_mode"] == "ranged" and ray["ability"] == "int" for ray in attacks["attacks"])
    assert result["details"]["spell_slot_deltas"] == [0, -1, 0, 0, 0, 0, 0, 0, 0]
    assert spell_result(save, "split", "cast", target, *faces)["replayed"]
    assert look(save)["spell_slots"][1] == slots[1] - 1
    if compare:
        repeat_save = save.with_name(save.stem + "-repeat.sqlite")
        repeated = book_and_split(repeat_save, compare=False)
        assert repeated["rolls"] == result["rolls"] and repeated["details"] == result["details"]
        def durable(save_path):
            import sqlite3
            with sqlite3.connect(save_path) as db:
                return (
                    db.execute("SELECT hp,slots_one,slots_two FROM play_state WHERE id=1").fetchone(),
                    db.execute("SELECT turn,round,action_spent FROM encounter WHERE id=1").fetchone(),
                    db.execute("SELECT id,hp FROM npc_combatant ORDER BY id").fetchall(),
                    db.execute("SELECT sequence,id,action,target,dice FROM game_event ORDER BY sequence").fetchall(),
                )
        assert durable(save) == durable(repeat_save)
    return result


def ninth_level(save):
    start_caster(save, 17)
    names = ["oak", "pine", "ash"]
    setup_targets(save, names)
    selected = (names * 4)[:10]
    result = spell_result(save, "ten", "cast", "scorching-ray@9 " + ",".join(selected), *([20, 1, 1, 1, 1] * 10))
    attacks = result["details"]["spell_attacks"]
    assert len(attacks["attacks"]) == attacks["attack_count"] == 10
    assert [ray["target"] for ray in attacks["attacks"]] == selected
    assert all(ray["critical"] and ray["damage"] == 4 for ray in attacks["attacks"])
    assert len(result["rolls"]) == 50 and result["details"]["spell_slot_deltas"] == [0] * 8 + [-1]


def cover_receipt(save):
    start_caster(save, 3)
    setup_targets(save, ["oak"])
    place(save, 6, 4, "cover")
    result = spell_result(save, "covered-ray", "cast", "scorching-ray oak,oak,oak",
                          15, 1, 1, 15, 1, 1, 15, 1, 1)
    strikes = result["details"]["spell_attacks"]["attacks"]
    assert all(strike["target_ac"] > 0 and strike["cover"] == 2 for strike in strikes), strikes


def cast_at_defeated_target(save):
    start_caster(save, 3)
    setup_targets(save, ["oak", "pine"], hp=6)
    result = spell_result(save, "defeat", "cast", "scorching-ray oak,oak,pine", 19, 3, 3, 19, 1, 1)
    first, second, third = result["details"]["spell_attacks"]["attacks"]
    assert first["hit"] and first["damage"] == 6
    assert second == {"target": "oak", "target_ref": {"kind": "npc", "id": "oak"},
                      "status": "target-defeated"}
    assert third["hit"] and third["damage"] == 2
    assert len(result["rolls"]) == 6


def first_ray_changes_the_second(save):
    start_caster(save, 5)
    add_mage(save, 9)
    spell_result(save, "web", "cast", "web 8,4", 1)
    spell_result(save, "struggle", "enemy-turn", "", 1)
    assert actor_view(save, "mage")["restrained"]
    result = spell_result(save, "rays", "cast", "scorching-ray mage", 19, 18, 2, 2, 1, 1, 2, 2)
    assert [roll["sides"] for roll in result["rolls"]] == [20, 20, 6, 6, 20, 20, 4, 4]
    assert [ray["hit"] for ray in result["details"]["spell_attacks"]["attacks"]] == [True, False, False]
    burned, _, _ = result["details"]["hazard_events"]
    assert burned["type"] == "web-burned" and not actor_view(save, "mage")["restrained"]
    assert look(save)["concentration"] == "Web"


def counter_and_npc_cast(save):
    start_caster(save, 3)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 8, 4)
    countered = spell_result(save, "countered", "cast", "scorching-ray mage")
    cast = countered["details"]["spell_attacks"]
    assert cast["countered_by"] == "mage" and cast["attacks"] == [] and not countered["rolls"]
    assert cast["candidates"] == [
        {"target": {"kind": "npc", "id": "mage"}, "decision": "selected", "result_index": None},
        {"target": {"kind": "npc", "id": "mage"}, "decision": "selected", "result_index": None},
        {"target": {"kind": "npc", "id": "mage"}, "decision": "selected", "result_index": None},
    ]
    assert look(save)["spell_slots"][1] == 1
    assert "Third-level slots 0" in run("npc", save, "mage")
    result = spell_result(save, "return-fire", "enemy-cast", "scorching-ray", 15, 1, 1, 1, 1)
    cast = result["details"]["spell_attacks"]
    assert cast["caster"] == "mage" and [ray["target"] for ray in cast["attacks"]] == ["worker"] * 3
    assert cast["source"] == {"kind": "npc", "id": "mage"}
    assert [ray["hit"] for ray in cast["attacks"]] == [True, False, False]
    assert [ray["natural"] for ray in cast["attacks"]] == [15, 1, 1]
    assert all(ray["attack_mode"] == "ranged" and ray["ability"] == "int" for ray in cast["attacks"])
    assert result["details"]["hp_delta"] == -2


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-scorching-ray-") as directory:
        root = Path(directory)
        book_and_split(root / "split.sqlite")
        ninth_level(root / "ninth.sqlite")
        cover_receipt(root / "cover.sqlite")
        cast_at_defeated_target(root / "defeated.sqlite")
        first_ray_changes_the_second(root / "web.sqlite")
        counter_and_npc_cast(root / "counter.sqlite")
    print("Multi-attack targeting, upcasting, Web fire, replay, rollback, Counterspell, and NPC casting passed.")
