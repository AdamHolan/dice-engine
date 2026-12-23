"""Check that registered cantrips work through the spellbook and normal combat."""

from pathlib import Path
import tempfile

from clouds import position
from conditions import actor_view
from hazards import add_mage
from healing import spell_result
from scorching_ray import setup_targets
from smoke import PACK, run
from spell_slots import look, start_caster
from willowbank import play


def spellbook(save):
    start_caster(save, 1)
    view = look(save)
    for slug in ("ray-of-frost", "fire-bolt", "sacred-flame"):
        assert view["known_spells"].split(", ").count(slug) == 1
        assert view["prepared_spells"].split(", ").count(slug) == 1
        assert "needs no preparation" in play(save, slug, "unprepare-spell", slug, fail=True)
        assert "Native spell execution: scaling" in run("spell", PACK, slug)


def fire_bolt_burns_web(save):
    start_caster(save, 5)
    add_mage(save, 9)
    spell_result(save, "web", "cast", "web 8,4", 1)
    spell_result(save, "struggle", "enemy-turn", "", 1)
    assert actor_view(save, "mage")["restrained"]
    slots = look(save)["spell_slots"]

    result = spell_result(save, "fire", "cast", "fire-bolt mage", 19, 18, 10, 8, 2, 2)
    assert "18 fire damage" in result["message"]
    attack, applied = result["details"]["rule_events"]
    assert attack["type"] == "attack" and attack["rule"] == "fire-bolt" and attack["hit"]
    assert attack["candidates"] == [
        {"target": {"kind": "npc", "id": "mage"}, "decision": "selected", "result_index": 0},
    ]
    assert attack["results"] == [{"total": attack["total"], "hit": True, "critical": attack["critical"]}]
    assert applied["target"] == {"kind": "npc", "id": "mage"}
    assert applied["type"] == "damage" and applied["amount"] == 18 and applied["damage_type"] == "fire"
    assert [roll["sides"] for roll in result["rolls"]] == [20, 20, 10, 10, 4, 4]
    burned, lit, damage = result["details"]["hazard_events"]
    assert burned["type"] == "web-burned" and burned["square"] == [9, 4]
    assert lit["spell"] == damage["spell"] == "burning-web" and damage["damage"] == 4
    assert not actor_view(save, "mage")["restrained"]
    view = look(save)
    assert [9, 4] not in view["difficult_cells"] and [8, 4] in view["difficult_cells"]
    assert view["concentration"] == "Web" and view["spell_slots"] == slots


def sacred_flame_ignores_cover(save):
    start_caster(save, 11)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    position(save, "watch", 9, 4)
    spell_result(save, "wall", "cast", "blade-barrier 7,1 7,9")
    spell_result(save, "hold", "enemy-turn", "")
    attack = spell_result(save, "shoot", "shoot", "watch", 13)
    assert "Three-quarters cover gives +5 AC" in attack["message"]
    spell_result(save, "hold-again", "enemy-turn", "")

    result = spell_result(save, "flame", "cast", "sacred-flame watch", 11, 2, 3, 4)
    save_result = result["details"]["spell_save"]
    assert save_result == {"spell": "sacred-flame", "caster": "worker", "target": "watch",
                           "caster_kind": "player", "target_kind": "npc",
                           "ability": "dex", "dc": 13, "damage_type": "radiant",
                           "candidates": [{"target": {"kind": "npc", "id": "watch"},
                                           "decision": "selected", "result_index": 0}],
                           "status": "resolved", "total": 12, "saved": False, "cover": 0, "damage": 9,
                           "targets": [{"target": "watch", "target_kind": "npc", "total": 12,
                                        "saved": False, "cover": 0, "damage": 9}]}
    assert save_result["targets"] == [{"target": "watch", "target_kind": "npc", "total": 12,
                                       "saved": False, "cover": 0, "damage": 9}], save_result
    assert result["details"]["spell_slot_deltas"] == [0] * 9
    save_event, damage = result["details"]["rule_events"]
    assert save_event["type"] == "saving-throw" and save_event["ability"] == "dex"
    assert save_event["cover"] == 0 and damage["amount"] == 9 and damage["damage_type"] == "radiant"
    replay = spell_result(save, "flame", "cast", "sacred-flame watch", 11, 2, 3, 4)
    assert replay["replayed"] and replay["details"] == result["details"]
    spell_result(save, "another-hold", "enemy-turn", "")
    result = spell_result(save, "resists", "cast", "sacred-flame watch", 20)
    assert result["details"]["spell_save"]["saved"] and result["details"]["spell_save"]["damage"] == 0
    save_event, = result["details"]["rule_events"]
    assert save_event["type"] == "saving-throw" and save_event["saved"]
    assert [roll["sides"] for roll in result["rolls"]] == [20]


def npc_casts_and_obscurity(save):
    start_caster(save, 5)
    add_mage(save, 9)
    npc = run("npc", save, "mage")
    assert "Prepared spells: ray-of-frost, fire-bolt, sacred-flame," in npc
    spell_result(save, "fog", "cast", "fog-cloud 8,4")
    spell_result(save, "holds", "enemy-turn", "")
    assert not actor_view(save, "mage")["visible_to_player"]
    assert "visible target" in play(save, "obscured", "cast", "sacred-flame mage", fail=True)
    spell_result(save, "clear", "end-concentration", "")
    spell_result(save, "pass", "end-turn", "")
    result = spell_result(save, "enemy-radiant", "enemy-cast", "sacred-flame", 1, 1, 1, 1, 1)
    assert result["details"]["spell_save"]["caster"] == "mage"
    assert result["details"]["spell_save"]["target"] == "worker"
    assert result["details"]["spell_save"]["dc"] == 17 and result["details"]["hp_delta"] == -4
    save_event, damage = result["details"]["rule_events"]
    assert save_event["source"] == {"kind": "npc", "id": "mage"}
    assert save_event["target"] == {"kind": "player", "id": "worker"}
    assert damage["damage_type"] == "radiant" and damage["amount"] == 4
    assert [roll["sides"] for roll in result["rolls"]] == [20, 8, 8, 8, 8]
    spell_result(save, "pass-again", "end-turn", "")
    result = spell_result(save, "enemy-fire", "enemy-cast", "fire-bolt", 19, 1, 1, 1, 1)
    assert result["details"]["hp_delta"] == -4
    attack_result = result["details"]["spell_attack_result"]
    assert attack_result["source"] == {"kind": "npc", "id": "mage"}
    assert attack_result["target"] == {"kind": "player", "id": "worker"}
    assert attack_result["attack_mode"] == "ranged" and attack_result["ability"] == "int"
    assert attack_result["natural"] == 19 and attack_result["hit"] and attack_result["damage"] == 4
    attack, applied = result["details"]["rule_events"]
    assert attack["source"] == {"kind": "npc", "id": "mage"}
    assert applied["target"] == {"kind": "player", "id": "worker"}
    assert [roll["sides"] for roll in result["rolls"]] == [20, 10, 10, 10, 10]


def counterspell_stops_the_save(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    result = spell_result(save, "countered", "cast", "sacred-flame mage")
    receipt = result["details"]["spell_save"]
    assert receipt["status"] == "countered" and receipt["countered_by"] == "mage"
    assert [event["type"] for event in result["details"]["rule_events"]] == ["spell-countered"]
    assert result["rolls"] == [] and result["details"]["spell_slot_deltas"] == [0] * 9
    assert "Third-level slots 0" in run("npc", save, "mage")


def eldritch_blast_tiers(root):
    assert "one to four beams" in run("spell", PACK, "eldritch-blast")
    for level, beams in ((1, 1), (4, 1), (5, 2), (10, 2), (11, 3), (16, 3), (17, 4)):
        save = root / f"beams-{level}.sqlite"
        start_caster(save, level)
        view = look(save)
        assert "eldritch-blast" in view["prepared_spells"].split(", ")
        assert "needs no preparation" in play(save, "unprepare", "unprepare-spell", "eldritch-blast", fail=True)
        setup_targets(save, ["oak", "pine"])
        targets = (["oak", "pine"] * 2)[:beams]
        result = spell_result(save, "blast", "cast", "eldritch-blast " + ",".join(targets), *([19, 10] * beams))
        cast = result["details"]["spell_attacks"]
        assert cast["attack_count"] == beams and cast["damage_type"] == "force" and cast["slot_level"] == 0
        assert [ray["target"] for ray in cast["attacks"]] == targets
        assert [ray["damage"] for ray in cast["attacks"]] == [10] * beams
        assert [roll["sides"] for roll in result["rolls"]] == [20, 10] * beams
        assert result["details"]["spell_slot_deltas"] == [0] * 9
        if level == 1:
            # Reed has CHA 10 and INT 16. The beam adds only +2 proficiency.
            assert cast["attacks"][0]["total"] == 21


def guiding_bolt_marks_one_beam(save):
    start_caster(save, 5)
    view = look(save)
    assert view["known_spells"].split(", ").count("guiding-bolt") == 1
    assert view["prepared_spells"].split(", ").count("guiding-bolt") == 1
    assert "advantage on the next attack" in run("spell", PACK, "guiding-bolt")
    play(save, "unprepare", "unprepare-spell", "guiding-bolt")
    assert "guiding-bolt" not in look(save)["prepared_spells"].split(", ")
    play(save, "prepare", "prepare-spell", "guiding-bolt")
    add_mage(save, 9)
    marked = spell_result(save, "bolt", "cast", "guiding-bolt@2 mage", 19, 1, 1, 1, 1, 1)
    assert [roll["sides"] for roll in marked["rolls"]] == [20] + [6] * 5
    assert marked["details"]["spell_slot_deltas"][1] == -1
    spell_result(save, "hold", "enemy-turn", "")
    result = spell_result(save, "blast", "cast", "eldritch-blast mage", 1, 19, 10, 1)
    assert [roll["sides"] for roll in result["rolls"]] == [20, 20, 10, 20]
    first, second = result["details"]["spell_attacks"]["attacks"]
    assert first["hit"] and first["damage"] == 10 and not second["hit"]
    consumed, = result["details"]["condition_events"]
    assert consumed["type"] == "condition-consumed" and consumed["condition"] == "guiding-bolt"


def npc_eldritch_blast(save):
    start_caster(save, 1)
    add_mage(save, 9)
    assert "eldritch-blast" in run("npc", save, "mage")
    spell_result(save, "wait", "end-turn", "")
    result = spell_result(save, "blasts", "enemy-cast", "eldritch-blast", 1, 1, 19, 2, 1)
    cast = result["details"]["spell_attacks"]
    assert cast["caster"] == "mage" and cast["attack_count"] == 4 and cast["slot_level"] == 0
    assert [ray["target"] for ray in cast["attacks"]] == ["worker"] * 4
    assert [ray["hit"] for ray in cast["attacks"]] == [False, False, True, False]
    assert result["details"]["hp_delta"] == -2


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-cantrips-") as directory:
        root = Path(directory)
        spellbook(root / "spellbook.sqlite")
        fire_bolt_burns_web(root / "web.sqlite")
        sacred_flame_ignores_cover(root / "cover.sqlite")
        npc_casts_and_obscurity(root / "npc.sqlite")
        counterspell_stops_the_save(root / "counterspell.sqlite")
        eldritch_blast_tiers(root)
        guiding_bolt_marks_one_beam(root / "guiding.sqlite")
        npc_eldritch_blast(root / "npc-beams.sqlite")
    print("Spell registry, cantrip tiers, Guiding Bolt marks, Web fire, cover, and NPC casting passed.")
