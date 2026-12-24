"""Exercise timed conditions through player and NPC turns and SQLite reloads."""

import json
from pathlib import Path
import sqlite3
import tempfile

from smoke import run
from spell_slots import look, start_caster
from willowbank import play, remove_condition_schema


def turn(save, turn_id, action, target="", *faces):
    dice = ("--dice", *map(str, faces)) if faces else ()
    result = json.loads(run("play-json", save, turn_id, "worker", action, target, *dice))
    return result["details"]["condition_events"]


def affected(save, actor):
    return next(row["paralyzed"] for row in look(save)["actors"] if row["id"] == actor)


def player_hold(save):
    start_caster(save, 5)
    play(save, "ward", "cast", "shield-of-faith")
    with sqlite3.connect(save) as db:
        remove_condition_schema(db)
        db.execute("PRAGMA user_version=22")
    assert look(save)["concentration"] == "Shield of Faith"
    assert look(save)["spell_slots"][:3] == [3, 3, 2]
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    saved = turn(save, "resisted", "cast", "hold-person watch", 20)
    assert [(event["type"], event["dc"]) for event in saved] == [("condition-resisted", 14)]
    assert not look(save)["concentration"] and not affected(save, "watch")
    play(save, "watch-miss", "enemy-melee", "--dice", "1")
    held_result = json.loads(run("play-json", save, "held", "worker", "cast", "hold-person watch", "--dice", "1"))
    held = held_result["details"]["condition_events"]
    assert [(event["type"], event["source"], event["target"]) for event in held] == [
        ("condition-applied", "worker", "watch"),
    ]
    assert [(event["rule"], event["type"]) for event in held_result["details"]["rule_events"]] == [
        ("hold-person", "saving-throw"), ("hold-person", "save-condition-resolved"),
    ]
    assert look(save)["concentration"] == "Hold Person" and affected(save, "watch")
    assert "can only end" in play(save, "blocked", "enemy-melee", fail=True)
    missed_result = json.loads(run("play-json", save, "failed-save", "worker", "enemy-turn", "", "--dice", "1"))
    missed = missed_result["details"]["condition_events"]
    assert missed[0]["type"] == "condition-save-failed" and affected(save, "watch")
    assert [(event["rule"], event["type"]) for event in missed_result["details"]["rule_events"]] == [
        ("hold-person", "repeat-save-resolved"),
    ]
    attack = play(save, "critical", "attack", "watch", "--dice", "18", "2", "1", "1")
    assert "critically hits" in attack
    ended_result = json.loads(run("play-json", save, "release", "worker", "enemy-turn", "", "--dice", "20"))
    ended = ended_result["details"]["condition_events"]
    assert [event["type"] for event in ended] == ["condition-save-succeeded", "condition-saved"]
    assert [(event["rule"], event["type"]) for event in ended_result["details"]["rule_events"]] == [
        ("hold-person", "repeat-save-resolved"), ("hold-person", "condition-cleaned-up"),
    ]
    assert not look(save)["concentration"] and not affected(save, "watch")
    assert json.loads(run("journal-json", save, "release"))["details"]["condition_events"] == ended


def npc_hold(save):
    start_caster(save, 5)
    play(save, "ward", "cast", "shield-of-faith")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    play(save, "fight", "fight", "mage", "--dice", "1", "18")
    assert turn(save, "held", "enemy-cast", "hold-person", 1)[0]["source"] == "mage"
    assert affected(save, "worker") and not look(save)["concentration"]
    assert "Level 2 slots: 2" in run("npc", save, "mage")
    assert "can only end" in play(save, "blocked", "step", "3,5", fail=True)
    assert turn(save, "struggle", "end-turn", "", 1)[0]["type"] == "condition-save-failed"
    result = play(save, "critical", "enemy-melee", "--dice", "18", "2", "1", "1")
    assert "for 4 damage" in result
    assert turn(save, "release", "end-turn", "", 20)[0]["type"] == "condition-save-succeeded"
    assert not affected(save, "worker")


def concentration_damage(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    play(save, "fight", "fight", "watch,mage", "--dice", "18", "8", "1")
    turn(save, "held", "cast", "hold-person watch", 1)
    turn(save, "watch-turn", "enemy-turn", "", 1)
    broken_result = json.loads(run("play-json", save, "hit", "worker", "enemy-cast", "magic-missile",
                                   "--dice", "1", "1", "1", "1"))
    broken = broken_result["details"]["condition_events"]
    assert [event["type"] for event in broken] == ["condition-concentration-ended"]
    assert [(event["rule"], event["type"]) for event in broken_result["details"]["rule_events"]] == [
        ("hold-person", "condition-cleaned-up"),
    ]
    assert not affected(save, "watch") and not look(save)["concentration"]
    turn(save, "held-again", "cast", "hold-person watch", 1)
    ended = turn(save, "dismissed", "end-concentration")
    assert ended[0]["type"] == "condition-concentration-ended" and not affected(save, "watch")


def npc_concentration_damage(save):
    start_caster(save, 5)
    run("npc-add", save, "holder", "First Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "blaster", "Second Wizard", "Willowbank", "archmage", "99", "0", "1")
    play(save, "fight", "fight", "holder,blaster", "--dice", "1", "18", "15")
    turn(save, "hold", "enemy-cast", "hold-person", 1)
    assert affected(save, "worker")
    result = run("play-json", save, "blast", "worker", "enemy-cast", "fireball 3,4",
                 "--dice", *("1",) * 8, "20", "20", "1")
    details = json.loads(result)["details"]
    player = next(hit for hit in details["area_cast"]["targets"] if hit["id"] == "worker")
    assert player["save_total"] is None and not player["saved"] and player["damage"] == 8
    assert [(event["type"], event["source"]) for event in details["condition_events"]] == [
        ("condition-concentration-ended", "holder"),
    ]
    assert not affected(save, "worker")


def humanoids_only(save):
    start_caster(save, 3)
    play(save, "granary", "move", "Willowbank Granary")
    play(save, "fight", "fight", "", "--dice", "18", "1")
    assert "humanoid" in play(save, "not-a-person", "cast", "hold-person granary-rat", fail=True)
    assert look(save)["spell_slots"][1] == 2


def frost_and_hold(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    play(save, "fight", "fight", "watch,mage", "--dice", "18", "9", "1")
    turn(save, "hold", "cast", "hold-person watch", 1)
    with sqlite3.connect(save) as db:
        db.executescript(
            "DROP TABLE recurring_heal; ALTER TABLE encounter_condition RENAME TO current_condition;"
            "CREATE TABLE encounter_condition AS SELECT encounter_id,source,target,kind,concentration,expires,dc "
            "FROM current_condition; DROP TABLE current_condition;"
            "ALTER TABLE encounter DROP COLUMN action_spent; ALTER TABLE npc_combatant DROP COLUMN necrotic_defense; ALTER TABLE npc_combatant DROP COLUMN acid_defense; ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified; PRAGMA user_version=23;"
        )
    assert affected(save, "watch") and look(save)["concentration"] == "Hold Person"
    turn(save, "watch-stays-immobile", "enemy-turn", "", 1)
    assert "misses" in play(save, "mage-miss", "enemy-cast", "ray-of-frost", "--dice", "1")
    assert "Missing a manual d8" in play(save, "incomplete", "cast", "ray-of-frost mage",
                                        "--dice", "18", "2", fail=True)
    slots = look(save)["spell_slots"]
    events = turn(save, "slow", "cast", "ray-of-frost mage", 18, 2, 2)
    assert [(event["type"], event["condition"]) for event in events] == [("condition-applied", "ray-of-frost")]
    with sqlite3.connect(save) as db:
        # A v24 save can contain both Hold Person and Ray of Frost.
        db.executescript("DROP TABLE recurring_heal; ALTER TABLE encounter DROP COLUMN action_spent; ALTER TABLE npc_combatant DROP COLUMN necrotic_defense; ALTER TABLE npc_combatant DROP COLUMN acid_defense; ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified; PRAGMA user_version=24;")
    view = look(save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (82,)
        assert not db.execute("PRAGMA foreign_key_check").fetchall()
    assert view["spell_slots"] == slots and view["concentration"] == "Hold Person"
    assert "HP 95/99" in run("npc", save, "mage")
    assert affected(save, "watch")
    turn(save, "watch-held", "enemy-turn", "", 1)
    mage = next(actor for actor in look(save)["actors"] if actor["id"] == "mage")
    assert mage["current"] and mage["frost_slowed"] and mage["movement_feet"] == 20
    events = turn(save, "mage-finishes", "enemy-cast", "ray-of-frost", 1)
    assert [(event["type"], event["condition"]) for event in events] == [("condition-expired", "ray-of-frost")]
    assert look(save)["concentration"] == "Hold Person"
    assert affected(save, "watch")


def frost_at_round_wrap(save):
    start_caster(save, 5)
    assert "known cantrip" in play(save, "unprepare-ray", "unprepare-spell", "ray-of-frost", fail=True)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    play(save, "fight", "fight", "mage", "--dice", "18", "1")
    play(save, "wait", "end-turn")
    turn(save, "slow", "enemy-cast", "ray-of-frost", 18, 16, 1, 1, 1, 1)
    player = next(actor for actor in look(save)["actors"] if actor["id"] == "worker")
    assert player["current"] and player["frost_slowed"] and player["movement_feet"] == 20
    assert "beyond your remaining movement" in play(save, "too-far", "step", "8,4", fail=True)
    play(save, "disengage", "disengage")
    assert "0 feet left" in play(save, "four-squares", "step", "7,4")
    events = turn(save, "mage-next-turn", "end-turn")
    assert [(event["source"], event["type"]) for event in events] == [("mage", "condition-expired")]
    assert not next(actor for actor in look(save)["actors"] if actor["id"] == "worker")["frost_slowed"]


def expiry(save):
    start_caster(save, 3)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    turn(save, "hold", "cast", "hold-person watch", 1)
    for round in range(1, 11):
        events = turn(save, f"watch-{round}", "enemy-turn", "", 1)
        if round != 10:
            assert affected(save, "watch")
            play(save, f"player-{round}", "end-turn")
    assert [event["type"] for event in events] == ["condition-save-failed", "condition-expired"]
    assert not affected(save, "watch") and not look(save)["concentration"]


def frost_does_not_stack(save):
    start_caster(save, 5)
    for name in ("first", "second"):
        run("npc-add", save, name, name.title(), "Willowbank", "archmage", "99", "0", "0")
    play(save, "fight", "fight", "first,second", "--dice", "18", "8", "1")
    play(save, "wait", "end-turn")
    turn(save, "first-ray", "enemy-cast", "ray-of-frost", 18, 16, 1, 1, 1, 1)
    turn(save, "second-ray", "enemy-cast", "ray-of-frost", 18, 1, 1, 1, 1)
    player = next(actor for actor in look(save)["actors"] if actor["id"] == "worker")
    assert player["movement_feet"] == 20
    events = turn(save, "first-next-turn", "end-turn")
    assert [(event["source"], event["type"]) for event in events] == [("first", "condition-expired")]
    assert next(actor for actor in look(save)["actors"] if actor["id"] == "worker")["frost_slowed"]
    events = turn(save, "second-next-turn", "enemy-cast", "ray-of-frost", 1, 2)
    assert [(event["source"], event["type"]) for event in events] == [("second", "condition-expired")]
    assert not next(actor for actor in look(save)["actors"] if actor["id"] == "worker")["frost_slowed"]


def marked(save, actor):
    return next(row["guiding_marked"] for row in look(save)["actors"] if row["id"] == actor)


def guiding_setup(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-defense", save, "watch", "force", "immunity")
    run("npc-defense", save, "watch", "radiant", "resistance")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    marked_events = turn(save, "guiding", "cast", "guiding-bolt@2 watch", 18, 17, 1, 1, 1, 1, 1)
    assert [(event["type"], event["condition"]) for event in marked_events] == [
        ("condition-applied", "guiding-bolt"),
    ]
    assert "HP 9/11" in run("npc", save, "watch")
    assert look(save)["spell_slots"][:2] == [4, 2] and marked(save, "watch")
    turn(save, "guard-waits", "enemy-melee", "", 1)
    assert marked(save, "watch")


def guiding_consumed_on_miss(save):
    guiding_setup(save)
    incomplete = play(save, "incomplete", "attack", "watch", "--dice", "18", "2", fail=True)
    assert "Missing a manual d6" in incomplete and marked(save, "watch")
    result = json.loads(run("play-json", save, "miss", "worker", "attack", "watch", "--dice", "2", "3"))
    assert "misses" in result["message"] and [die["face"] for die in result["rolls"]] == [2, 3]
    assert [event["type"] for event in result["details"]["condition_events"]] == ["condition-consumed"]
    assert not marked(save, "watch")
    replay = json.loads(run("play-json", save, "miss", "worker", "attack", "watch", "--dice", "2", "3"))
    assert replay["replayed"] and replay["details"] == result["details"]


def guiding_expires_after_auto_hit_spell(save):
    guiding_setup(save)
    events = turn(save, "missile", "cast", "magic-missile watch", 1, 1, 1)
    assert [(event["type"], event["condition"]) for event in events] == [("condition-expired", "guiding-bolt")]
    assert not marked(save, "watch") and "HP 9/11" in run("npc", save, "watch")


def guiding_cancels_disadvantage(save):
    guiding_setup(save)
    events = turn(save, "ray", "cast", "ray-of-frost watch", 18, 1, 1)
    assert [(event["type"], event["condition"]) for event in events] == [
        ("condition-consumed", "guiding-bolt"), ("condition-applied", "ray-of-frost"),
    ]
    assert not marked(save, "watch")


def guiding_helps_another_attacker(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    play(save, "fight", "fight", "watch,mage", "--dice", "1", "9", "18")
    events = turn(save, "mark", "enemy-cast", "guiding-bolt", 18, 1, 1, 1, 1)
    assert [(event["source"], event["target"]) for event in events] == [("mage", "worker")]
    assert marked(save, "worker") and "First-level slots 0" in run("npc", save, "mage")
    result = json.loads(run("play-json", save, "guard-swings", "worker", "enemy-melee", "--dice", "1", "14", "2"))
    assert [die["face"] for die in result["rolls"]] == [1, 14, 2]
    assert "hits" in result["message"] and not marked(save, "worker")
    assert result["details"]["condition_events"][0]["type"] == "condition-consumed"


def guiding_opportunity_attack(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    play(save, "fight", "fight", "watch,mage", "--dice", "10", "1", "18")
    turn(save, "mark", "enemy-cast", "guiding-bolt", 18, 1, 1, 1, 1)
    result = json.loads(run("play-json", save, "leave-reach", "worker", "step", "1,4", "--dice", "1", "18", "2"))
    assert "Guard opportunity attack hits" in result["message"]
    assert [die["face"] for die in result["rolls"]] == [1, 18, 2]
    assert result["details"]["condition_events"][0]["type"] == "condition-consumed"
    assert not marked(save, "worker")


def actor_view(save, actor):
    return next(row for row in look(save)["actors"] if row["id"] == actor)


def shock_and_step(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "watch", "hunt")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    slots = look(save)["spell_slots"]
    result = json.loads(run("play-json", save, "shock", "worker", "cast", "shocking-grasp watch", "--dice", "18", "2", "2"))
    assert "4 lightning damage" in result["message"]
    assert [die["face"] for die in result["rolls"]] == [18, 2, 2]
    assert result["details"]["condition_events"][0]["condition"] == "shocked"
    with sqlite3.connect(save) as db:
        db.executescript("DROP TABLE recurring_heal; ALTER TABLE npc_combatant DROP COLUMN necrotic_defense; ALTER TABLE npc_combatant DROP COLUMN acid_defense; ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified; PRAGMA user_version=26;")
    assert look(save)["spell_slots"] == slots
    player, guard = actor_view(save, "worker"), actor_view(save, "watch")
    assert player["current"] and player["action_spent"] and player["movement_feet"] == 30
    assert guard["shocked"] and not guard["reaction_available"]
    assert "Reaction unavailable" in run("npc", save, "watch")
    assert "already spent your action" in play(save, "attack-again", "attack", "watch", fail=True)
    assert "already spent your action" in play(save, "disengage", "disengage", fail=True)
    move = play(save, "move-away", "step", "1,4")
    assert "You move to 1,4 with 20 feet left" in move and "opportunity" not in move
    expired = turn(save, "finish", "end-turn")
    assert [(event["type"], event["target"]) for event in expired] == [("condition-expired", "watch")]
    assert not actor_view(save, "watch")["shocked"] and actor_view(save, "watch")["reaction_available"]
    play(save, "pursue", "enemy-turn", "--dice", "1")
    assert not actor_view(save, "worker")["action_spent"]
    assert "opportunity attack misses" in play(save, "now-provokes", "step", "1,7", "--dice", "1")


def shock_miss_and_range(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "watch", "--dice", "18", "1")
    play(save, "move-close", "step", "2,4", "--dice", "1")
    play(save, "pass", "end-turn")
    play(save, "guard-holds", "enemy-turn")
    assert "target within 5 feet" in play(save, "too-far", "cast", "shocking-grasp watch", fail=True)
    assert not actor_view(save, "worker")["action_spent"]
    play(save, "approach", "step", "3,4")
    assert "misses" in play(save, "miss", "cast", "shocking-grasp watch", "--dice", "1")
    assert actor_view(save, "worker")["action_spent"] and not actor_view(save, "watch")["shocked"]
    assert "opportunity attack misses" in play(save, "provoked", "step", "1,4", "--dice", "1")


def npc_shocking_grasp(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    play(save, "fight", "fight", "mage,watch", "--dice", "18", "9", "1")
    play(save, "wait", "end-turn")
    events = turn(save, "mage-shocks", "enemy-cast", "shocking-grasp", 18, 1, 1, 1, 1)
    assert [(event["source"], event["target"], event["condition"]) for event in events] == [("mage", "worker", "shocked")]
    player = actor_view(save, "worker")
    assert player["shocked"] and not player["reaction_available"]
    events = turn(save, "guard-finishes", "enemy-turn")
    assert [(event["type"], event["target"]) for event in events] == [("condition-expired", "worker")]
    player = actor_view(save, "worker")
    assert player["current"] and not player["shocked"] and player["reaction_available"]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-conditions-") as directory:
        root = Path(directory)
        player_hold(root / "player.sqlite")
        npc_hold(root / "npc.sqlite")
        concentration_damage(root / "damage.sqlite")
        npc_concentration_damage(root / "npc-damage.sqlite")
        humanoids_only(root / "humanoids.sqlite")
        expiry(root / "expiry.sqlite")
        frost_and_hold(root / "frost-and-hold.sqlite")
        frost_at_round_wrap(root / "round-wrap.sqlite")
        frost_does_not_stack(root / "stack.sqlite")
        guiding_consumed_on_miss(root / "guiding-miss.sqlite")
        guiding_expires_after_auto_hit_spell(root / "guiding-expiry.sqlite")
        guiding_cancels_disadvantage(root / "guiding-ranged.sqlite")
        guiding_helps_another_attacker(root / "guiding-team.sqlite")
        guiding_opportunity_attack(root / "guiding-reaction.sqlite")
        shock_and_step(root / "shocking.sqlite")
        shock_miss_and_range(root / "shocking-miss.sqlite")
        npc_shocking_grasp(root / "shocking-npc.sqlite")
    print("Condition timing, movement, concentration, attack riders, reaction denial, and migration passed.")
