"""Exercise Contagion's cumulative saves, durable progression, and chosen outcome."""

import json
from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from smoke import run
from spell_slots import look, start_caster
from willowbank import play


def result(save, event_id, actor, action, target="", *faces):
    dice = ("--dice", *map(str, faces)) if faces else ()
    return json.loads(run("play-json", save, event_id, actor, action, target, *dice))


def cumulative_saves_and_choice(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE npc_combatant SET higher_slots=8 WHERE id='mage'")
    play(save, "fight", "fight", "mage", "--dice", "1", "20")

    cast = result(save, "contagion", "worker", "enemy-cast", "contagion", 20)
    assert "is poisoned" in cast["message"]
    assert cast["details"]["condition_events"][-1]["type"] == "condition-applied"
    assert [(event["rule"], event["type"]) for event in cast["details"]["rule_events"]] == [
        ("contagion", "attack"), ("contagion", "condition-applied"),
    ]

    failed = result(save, "save-one", "worker", "end-turn", "", 1)
    assert [(event["type"], event["successes"], event["failures"])
            for event in failed["details"]["condition_events"]] == [("condition-save-failed", 0, 1)]
    with sqlite3.connect(save) as db:
        db.execute("PRAGMA foreign_keys=ON")
        assert db.execute("SELECT stage,disease,successes,failures FROM contagion_effect WHERE target_actor_id='worker'").fetchone() == (0, 0, 0, 1)
        db.execute("DELETE FROM encounter_opening")
        db.execute("DELETE FROM encounter WHERE id=1")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "new-fight", "fight", "watch", "--dice", "20", "1")
    passed = result(save, "save-two", "worker", "end-turn", "", 20)
    assert passed["details"]["condition_events"][0]["type"] == "condition-save-succeeded"
    assert (passed["details"]["condition_events"][0]["successes"], passed["details"]["condition_events"][0]["failures"]) == (1, 1)
    play(save, "watch-misses", "enemy-melee", "", "--dice", "1")
    failed = result(save, "save-three", "worker", "end-turn", "", 1)
    assert failed["details"]["condition_events"][-1]["type"] == "condition-save-failed"
    assert (failed["details"]["condition_events"][-1]["successes"], failed["details"]["condition_events"][-1]["failures"]) == (1, 2)
    play(save, "watch-misses-again", "enemy-melee", "", "--dice", "1")
    transition = result(save, "save-four", "worker", "end-turn", "", 1)
    assert [(event["rule"], event["type"], event.get("stage")) for event in transition["details"]["rule_events"]] == [
        ("contagion", "repeat-save-resolved", None),
        ("contagion", "condition-transitioned", "disease-selection"),
    ]
    pending = run("play-json", save, "select-disease", "worker", "choose-disease", "worker blinding-sickness")
    assert "blinding-sickness" in pending
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT stage,disease,successes,failures FROM contagion_effect WHERE target_actor_id='worker'").fetchone() == (2, 1, 1, 3)
    assert "kept 7" in run("check", save, "blind-wisdom", "worker", "perception", "10", "--dice", "15", "7")


def schema_migration(save):
    start_caster(save, 1)
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE contagion_effect; PRAGMA user_version=52;")
    look(save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT count(*) FROM sqlite_schema WHERE name='contagion_effect'").fetchone() == (1,)


def initial_attack_miss(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE npc_combatant SET higher_slots=8 WHERE id='mage'")
    play(save, "fight", "fight", "mage", "--dice", "1", "20")
    cast = result(save, "contagion-misses", "worker", "enemy-cast", "contagion", 1)
    assert "misses with Contagion" in cast["message"]
    assert [(event["rule"], event["type"], event.get("hit"))
            for event in cast["details"]["rule_events"]] == [("contagion", "attack", False)]
    assert cast["details"]["condition_events"] == []
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM contagion_effect").fetchone() == (0,)


def condition_migration(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "20", "1")
    with sqlite3.connect(save) as db:
        db.execute("INSERT INTO encounter_condition VALUES(1,0,1,4,0,0,1,0,0,0,0,0)")
        db.execute("PRAGMA user_version=53")
    look(save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT source,target,kind,expires_round FROM encounter_condition").fetchall() == [(0, 1, 4, 1)]
        assert not db.execute("PRAGMA foreign_key_check").fetchall()


def slimy_doom_stuns_on_damage(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    with sqlite3.connect(save) as db:
        db.execute("INSERT INTO contagion_effect VALUES('worker','worker',2,6,604800,14,1,3)")
    play(save, "fight", "fight", "watch", "--dice", "20", "1")
    play(save, "yield", "end-turn")
    hit = result(save, "slimy-hit", "worker", "enemy-melee", "", 19, 4)
    assert hit["details"]["condition_events"][-1]["condition"] == "slimy-doom-stunned"
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT source,target,kind,expires_round FROM encounter_condition").fetchall() == [(0, 0, 15, 2)]
    assert "incapacitated" in play(save, "stunned-step", "step", "4,4", fail=True)
    ended = result(save, "stun-ends", "worker", "end-turn")
    assert [event["type"] for event in ended["details"]["condition_events"]] == ["condition-expired"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_condition WHERE kind=15").fetchone() == (0,)


def mindfire_confusion_turn(save, behavior):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    with sqlite3.connect(save) as db:
        db.execute("INSERT INTO contagion_effect VALUES('watch','worker',2,4,604800,14,1,3)")
    play(save, "fight", "fight", "watch", "--dice", "20", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=?,y=4 WHERE seat=1", (4 if behavior in (7, 8) else 8,))
    faces = (behavior, 2) if behavior == 1 else (behavior, 1, 19, 4) if behavior in (7, 8) else (behavior,)
    started = result(save, "mindfire-turn", "worker", "end-turn", "", *faces)
    assert f"rolls {behavior} on Mindfire's Confusion table" in started["message"]
    assert not actor_view(save, "watch")["reaction_available"]
    if behavior == 1:
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT x,y FROM encounter_fighter WHERE seat=1").fetchone() != (8, 4)
    elif 2 <= behavior <= 6:
        with sqlite3.connect(save) as db:
            hp = db.execute("SELECT hp FROM npc_combatant WHERE id='watch'").fetchone()[0]
        play(save, "mindfire-acts", "enemy-turn")
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT hp FROM npc_combatant WHERE id='watch'").fetchone()[0] == hp
            assert db.execute("SELECT x,y FROM encounter_fighter WHERE seat=1").fetchone() == (8, 4)
    elif behavior in (7, 8):
        assert started["details"]["hp_delta"] < 0
    else:
        assert not started["details"].get("condition_events")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-contagion-") as directory:
        root = Path(directory)
        cumulative_saves_and_choice(root / "campaign.sqlite")
        initial_attack_miss(root / "attack-miss.sqlite")
        slimy_doom_stuns_on_damage(root / "slimy-doom.sqlite")
        for behavior in (1, 3, 7, 9):
            mindfire_confusion_turn(root / f"mindfire-{behavior}.sqlite", behavior)
        schema_migration(root / "migration.sqlite")
        condition_migration(root / "condition-migration.sqlite")
    print("Contagion progression, disease choice, Slimy Doom stun, and save migration passed.")
