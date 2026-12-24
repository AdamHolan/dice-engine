"""Exercise persistent combat sides and typed targets through CLI commands."""

import json
from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from encounters import create
from healing import spell_result
from smoke import run
from willowbank import play


def allies_share_combat_rules(save):
    create(save)
    run("npc-add", save, "worker", "Reed's Ally", "Willowbank", "guard")
    run("npc-add", save, "watch", "Hostile Guard", "Willowbank", "guard")
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE npc_combatant DROP COLUMN side; PRAGMA user_version=46;")
    assert "Side: hostile" in run("npc", save, "watch")
    run("npc-side", save, "worker", "party")
    play(save, "join", "recruit", "worker")
    assert "at least one hostile" in play(save, "no-hostile", "fight", "worker", fail=True)
    spell_result(save, "fight", "fight", "worker,watch", 19, 15, 1)
    assert "already in an encounter" in run("npc-side", save, "worker", "hostile", fail=True)
    assert "active combat" in play(save, "no-dismiss", "dismiss", "worker", fail=True)
    position(save, "worker", 4, 4)
    assert spell_result(save, "leave-allied-reach", "step", "2,4")["rolls"] == []
    position(save, "worker", 6, 4)
    position(save, "watch", 7, 4)
    actors = json.loads(run("look-json", save))["actors"]
    assert [(a["kind"], a["id"], a["side"]) for a in actors] == [
        ("player", "worker", "party"), ("npc", "worker", "party"), ("npc", "watch", "hostile"),
    ]
    assert "on your side" in play(save, "player-friendly", "attack", "npc:worker", fail=True)
    spell_result(save, "player-pass", "end-turn", "")
    assert "on the same side" in play(save, "ally-friendly", "npc-melee", "player:worker", fail=True)
    hit = spell_result(save, "ally-attacks", "npc-melee", "npc:watch", 19, 4)["details"]["melee"]
    assert hit["source"] == {"kind": "npc", "id": "worker"} and hit["target"] == {"kind": "npc", "id": "watch"}
    assert hit["damage"] == 5 and "HP 6/11" in run("npc", save, "watch")
    reply = spell_result(save, "hostile-retaliates", "npc-turn", "", 19, 1)
    assert reply["details"]["melee"]["target"] == {"kind": "npc", "id": "worker"}
    assert reply["details"]["hp_delta"] == 0 and "HP 9/11" in run("npc", save, "worker")
    spell_result(save, "player-pass-again", "end-turn", "")
    result = spell_result(save, "ally-finishes", "npc-turn", "", 19, 5)
    assert result["details"]["melee"]["damage"] == 6
    assert "HP 0/11" in run("npc", save, "watch")
    assert spell_result(save, "ally-finishes", "npc-turn", "", 19, 5)["replayed"]
    play(save, "road", "move", "South Road")
    play(save, "leave", "dismiss", "worker")
    play(save, "rejoin", "recruit", "worker")
    ally = run("npc", save, "worker")
    assert "in South Road" in ally and "HP 9/11" in ally
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter").fetchone() == (0,)
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def ally_spell_targets_hostile(save):
    create(save)
    run("npc-add", save, "mage", "Allied Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-side", save, "mage", "party")
    run("npc-add", save, "watch", "Hostile Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,watch", 19, 15, 1)
    position(save, "mage", 5, 4)
    position(save, "watch", 8, 4)
    spell_result(save, "pass", "end-turn", "")
    assert "on the same side" in play(save, "no-friendly-ray", "npc-cast",
                                      "ray-of-frost player:worker", fail=True)
    result = spell_result(save, "ray", "npc-cast", "ray-of-frost npc:watch", 19, 1, 1, 1, 1)
    assert "hits Hostile Guard for 4 cold damage" in result["message"]
    assert "HP 7/11" in run("npc", save, "watch")


def timed_companion_expires(save):
    create(save)
    run("npc-add", save, "worker", "Allied Wizard", "Willowbank", "archmage")
    run("npc-side", save, "worker", "party")
    run("npc-add", save, "watch", "Hostile Guard", "Willowbank", "guard")
    run("npc-add", save, "other", "Other Guard", "Willowbank", "guard")
    assert "active encounter" in play(save, "too-early", "call-companion", "worker 1", fail=True)
    spell_result(save, "fight", "fight", "watch", 19, 1)
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE encounter_companion; PRAGMA user_version=47;")
    assert "1-10" in play(save, "bad-duration", "call-companion", "worker 0", fail=True)
    assert "party NPC" in play(save, "wrong-side", "call-companion", "other 1", fail=True)
    joined = spell_result(save, "call", "call-companion", "npc:worker 1", 10)["details"]["companion_events"]
    assert joined == [{
        "event": "joined", "actor": {"kind": "npc", "id": "worker"},
        "source": {"kind": "player", "id": "worker"}, "initiative": 12, "until_round": 2,
    }]
    actors = json.loads(run("look-json", save))["actors"]
    ally = next(a for a in actors if a["kind"] == "npc" and a["id"] == "worker")
    assert ally["current"] and ally["companion_until_round"] == 2
    spell_result(save, "hold", "npc-cast", "hold-person npc:watch", 1)
    assert next(a for a in json.loads(run("look-json", save))["actors"] if a["id"] == "watch")["paralyzed"]
    expired = spell_result(save, "pass", "npc-turn", "", 1)
    assert expired["details"]["companion_events"] == [dict(joined[0], event="expired")]
    assert "Allied Wizard leaves the fight" in expired["message"]
    assert "condition-source-left" in [event["type"] for event in expired["details"]["condition_events"]]
    actors = json.loads(run("look-json", save))["actors"]
    assert [(a["id"], a["current"], a["paralyzed"]) for a in actors] == [
        ("worker", True, False), ("watch", False, False),
    ]
    assert "only once" in play(save, "recall", "call-companion", "worker 1", fail=True)
    replay = spell_result(save, "call", "call-companion", "npc:worker 1", 10)
    assert replay["replayed"] and replay["details"]["companion_events"] == joined
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_companion").fetchone() == (0,)
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def fast_companion_joins_next_round(save, defeated):
    create(save)
    run("npc-add", save, "ally", "Allied Guard", "Willowbank", "guard", "1", "0", "0")
    run("npc-side", save, "ally", "party")
    run("npc-add", save, "watch", "Hostile Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "watch", 10, 1)
    spell_result(save, "call", "call-companion", "ally 1", 20)
    position(save, "ally", 6, 4)
    position(save, "watch", 7, 4)
    faces = (19, 1) if defeated else (1,)
    hostile = spell_result(save, "hostile-turn", "npc-melee", "npc:ally", *faces)
    if defeated:
        assert hostile["details"]["companion_events"][0]["event"] == "defeated"
        assert "HP 0/11" in run("npc", save, "ally")
    else:
        assert "companion_events" not in hostile["details"]
        actors = json.loads(run("look-json", save))["actors"]
        assert next(actor for actor in actors if actor["current"])["id"] == "ally"
        attack = spell_result(save, "ally-turn", "npc-turn", "", 19, 1)
        assert attack["details"]["melee"]["target"]["id"] == "watch"
        assert attack["details"]["companion_events"][0]["event"] == "expired"
    assert [(a["id"], a["current"]) for a in json.loads(run("look-json", save))["actors"]] == [
        ("worker", True), ("watch", False),
    ]


def companion_leaves_when_combat_ends(save):
    create(save)
    run("npc-add", save, "ally", "Allied Guard", "Willowbank", "guard")
    run("npc-side", save, "ally", "party")
    run("npc-add", save, "watch", "Hostile Guard", "Willowbank", "guard", "1", "0", "0")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    spell_result(save, "call", "call-companion", "ally 3", 10)
    position(save, "ally", 6, 4)
    position(save, "watch", 7, 4)
    ended = spell_result(save, "ally-finishes", "npc-melee", "npc:watch", 19, 1)
    assert [event["event"] for event in ended["details"]["companion_events"]] == ["encounter-ended"]
    assert json.loads(run("look-json", save))["actors"] == []
    assert "HP 11/11" in run("npc", save, "ally")
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_companion").fetchone() == (0,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-sides-") as directory:
        root = Path(directory)
        allies_share_combat_rules(root / "combat.sqlite")
        ally_spell_targets_hostile(root / "spells.sqlite")
        timed_companion_expires(root / "companion.sqlite")
        fast_companion_joins_next_round(root / "fast-companion.sqlite", defeated=False)
        fast_companion_joins_next_round(root / "defeated-companion.sqlite", defeated=True)
        companion_leaves_when_combat_ends(root / "encounter-ended.sqlite")
    print("Combat sides, typed targeting, NPC actions, and timed companion lifecycle passed.")
