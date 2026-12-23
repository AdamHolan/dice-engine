"""Check Hideous Laughter turn-end and damage-triggered save lifecycle."""

import json
from pathlib import Path
import sqlite3
import tempfile

from spell_slots import look, start_caster
from smoke import run
from willowbank import play


def result(save, event_id, actor, action, target="", *faces):
    dice = ("--dice", *map(str, faces)) if faces else ()
    return json.loads(run("play-json", save, event_id, actor, action, target, *dice))["details"]


def player_casts_on_npc(save):
    start_caster(save, 5)
    assert "hideous-laughter" in look(save)["known_spells"]
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")

    cast = result(save, "laugh", "worker", "cast", "hideous-laughter watch", 1)
    assert [(event["rule"], event["type"]) for event in cast["rule_events"]] == [
        ("hideous-laughter", "saving-throw"), ("hideous-laughter", "save-condition-resolved"),
    ]
    assert cast["condition_events"][-1]["type"] == "condition-applied"
    watch = next(actor for actor in look(save)["actors"] if actor["id"] == "watch")
    assert watch["prone"] and look(save)["concentration"] == "Hideous Laughter"

    # The target's end-turn save is normal; a failure leaves the linked effects active.
    end = result(save, "watch-turn", "worker", "enemy-turn", "", 1)
    assert [(event["rule"], event["type"]) for event in end["rule_events"]] == [
        ("hideous-laughter", "repeat-save-resolved"),
    ]
    assert next(actor for actor in look(save)["actors"] if actor["id"] == "watch")["prone"]

    # A damage-triggered save has advantage: 20 succeeds against this DC even
    # though the other d20 is a 1. Ending the condition clears its prone rider.
    damaged = result(save, "hurt-watch", "worker", "cast", "fire-bolt watch", 18, 18, 1, 1, 1, 20)
    assert [(event["rule"], event["type"]) for event in damaged["rule_events"]
            if event["rule"] == "hideous-laughter"] == [
        ("hideous-laughter", "damage-save-resolved"),
        ("hideous-laughter", "condition-cleaned-up"),
    ]
    assert [event["type"] for event in damaged["condition_events"]] == [
        "condition-damage-save-succeeded", "condition-saved",
    ]
    watch = next(actor for actor in look(save)["actors"] if actor["id"] == "watch")
    assert not watch["prone"] and look(save)["concentration"] is None


def npc_casts_on_player(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "mage,watch", "--dice", "18", "15", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=4,y=4 WHERE npc_id='watch'")
    play(save, "yield", "end-turn")
    cast = result(save, "mage-laughs", "worker", "enemy-cast", "hideous-laughter", 1)
    assert cast["condition_events"][-1]["type"] == "condition-applied"
    assert next(actor for actor in look(save)["actors"] if actor["id"] == "worker")["prone"]

    # A low damage-triggered save leaves the player incapacitated and prone;
    # the next ordinary end-turn save can clear both effects.
    hit = result(save, "guard-hits", "worker", "enemy-melee", "", 18, 18, 1, 1, 2)
    damage_save = next(event for event in hit["rule_events"] if event["type"] == "damage-save-resolved")
    assert not damage_save["saved"]
    assert next(actor for actor in look(save)["actors"] if actor["id"] == "worker")["prone"]
    assert "only end their turn" in play(save, "cannot-move", "step", "2,4", fail=True)
    ended = result(save, "worker-end-turn", "worker", "end-turn", "", 20)
    assert [(event["rule"], event["type"]) for event in ended["rule_events"]] == [
        ("hideous-laughter", "repeat-save-resolved"),
        ("hideous-laughter", "condition-cleaned-up"),
    ]
    assert not next(actor for actor in look(save)["actors"] if actor["id"] == "worker")["prone"]


def concentration_ends(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    result(save, "laugh", "worker", "cast", "hideous-laughter watch", 1)
    assert next(actor for actor in look(save)["actors"] if actor["id"] == "watch")["prone"]
    ended = result(save, "drop-focus", "worker", "end-concentration")
    assert [(event["rule"], event["type"]) for event in ended["rule_events"]] == [
        ("hideous-laughter", "condition-cleaned-up"),
    ]
    assert ended["condition_events"][-1]["type"] == "condition-concentration-ended"
    assert not next(actor for actor in look(save)["actors"] if actor["id"] == "watch")["prone"]



def preexisting_prone(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET prone=1 WHERE npc_id='watch'")
    result(save, "laugh", "worker", "cast", "hideous-laughter watch", 1)
    result(save, "drop-focus", "worker", "end-concentration")
    assert next(actor for actor in look(save)["actors"] if actor["id"] == "watch")["prone"]


def low_intelligence_rejected(save):
    start_caster(save, 5)
    play(save, "granary", "move", "Willowbank Granary")
    play(save, "fight", "fight", "", "--dice", "18", "1")
    slots = look(save)["spell_slots"][0]
    assert "Intelligence above 4" in play(save, "rat-proof", "cast", "hideous-laughter granary-rat", "--dice", "1", fail=True)
    assert look(save)["spell_slots"][0] == slots


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-laughter-") as directory:
        root = Path(directory)
        player_casts_on_npc(root / "npc-target.sqlite")
        npc_casts_on_player(root / "player-target.sqlite")
        concentration_ends(root / "concentration.sqlite")
        preexisting_prone(root / "preexisting-prone.sqlite")
        low_intelligence_rejected(root / "low-intelligence.sqlite")
    print("Hideous Laughter end-turn saves, damage advantage, linked prone, concentration, and player/NPC targets passed.")
