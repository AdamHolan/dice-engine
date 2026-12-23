"""Exercise persistent obscurity, wind dispersal, and turn-start action costs."""

from pathlib import Path
import sqlite3
import tempfile

from conditions import actor_view
from healing import spell_result
from smoke import run
from spell_slots import look, start_caster
from terrain import place
from willowbank import play


def position(save, actor, x, y):
    with sqlite3.connect(save) as db:
        db.execute("UPDATE encounter_fighter SET x=?, y=? WHERE npc_id=?", (x, y, actor))


def fog_and_wind(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 9, 4)
    for x in range(1, 16):
        place(save, x, 3, "wall")
        place(save, x, 6, "wall")

    fog = spell_result(save, "fog", "enemy-cast", "fog-cloud 7,4")
    created, = fog["details"]["cloud_events"]
    assert created["type"] == "created" and created["caster"] == "mage"
    assert [7, 4] in look(save)["cloud_cells"] and [7, 7] not in look(save)["cloud_cells"]
    assert not actor_view(save, "mage")["visible_to_player"]
    assert "A spell area obscures" in play(save, "blocked", "cast", "magic-missile mage", fail=True)
    spell_result(save, "step", "step", "4,4")

    gust = spell_result(save, "wind", "cast", "gust-of-wind 15,4", 20)
    dispersed, = gust["details"]["cloud_events"]
    assert dispersed["type"] == "dispersed" and dispersed["spell"] == "fog-cloud"
    assert "disperses Fog Cloud" in gust["message"]
    assert look(save)["cloud_cells"] == [] and actor_view(save, "mage")["visible_to_player"]
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM encounter_cloud").fetchone() == (0,)
    fog = spell_result(save, "new-fog", "enemy-cast", "fog-cloud@2 7,4")
    assert [event["type"] for event in fog["details"]["cloud_events"]] == ["created", "dispersed"]
    assert look(save)["cloud_cells"] == []
    missile = spell_result(save, "clear-shot", "cast", "magic-missile mage", 1, 1, 1, 20)
    assert "6 force damage" in missile["message"]


def stinking_cloud_action_budget(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 10, 4)
    rejected = play(save, "extra-die", "enemy-cast", "stinking-cloud 4,4", "--dice", "1", "20", fail=True)
    assert "used 1 of the 2 supplied dice" in rejected
    assert look(save)["cloud_cells"] == [] and actor_view(save, "mage")["current"]
    cloud = spell_result(save, "cloud", "enemy-cast", "stinking-cloud 4,4", 1)
    created, save_event = cloud["details"]["cloud_events"]
    assert created["spell"] == "stinking-cloud"
    assert save_event["type"] == "turn-start-save" and save_event["target"] == "worker"
    assert not save_event["saved"] and not save_event["immune"]
    assert actor_view(save, "worker")["action_spent"]
    assert "already spent your action" in play(save, "blocked", "cast", "fireball 8,4", fail=True)

    spell_result(save, "move", "step", "2,4")
    bonus = spell_result(save, "bonus", "cast", "healing-word", 1)
    assert bonus["details"]["healing"]["spell"] == "healing-word"
    assert actor_view(save, "worker")["action_spent"]
    spell_result(save, "end", "end-turn", "")
    passed = spell_result(save, "hold", "enemy-turn", "", 20)
    save_event, = passed["details"]["cloud_events"]
    assert save_event["saved"] and not actor_view(save, "worker")["action_spent"]


def enemy_moves_while_retching(save):
    start_caster(save, 5)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "watch", "hunt")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    position(save, "watch", 7, 4)
    cast = spell_result(save, "cast", "cast", "stinking-cloud 8,4", 1)
    assert cast["details"]["cloud_events"][-1]["target"] == "watch"
    assert actor_view(save, "watch")["action_spent"]
    hp = look(save)["hp"]
    result = spell_result(save, "move", "enemy-turn", "")
    assert "advances" in result["message"]
    assert actor_view(save, "watch")["x"] < 7 and look(save)["hp"] == hp
    run("npc-defense", save, "watch", "poison", "immunity")
    result = spell_result(save, "pass", "end-turn", "")
    save_event, = result["details"]["cloud_events"]
    assert save_event["immune"] and save_event["saved"] and save_event["total"] is None
    assert result["rolls"] == [] and not actor_view(save, "watch")["action_spent"]
    ended = spell_result(save, "advance", "enemy-turn", "", 1)
    assert "misses" in ended["message"]
    result = spell_result(save, "drop", "end-concentration", "")
    assert result["details"]["cloud_events"][-1]["type"] == "concentration-ended"
    assert look(save)["cloud_cells"] == []


def upcast_fog_and_concentration(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 9, 4)
    fog = spell_result(save, "fog", "enemy-cast", "fog-cloud@2 9,4")
    assert fog["details"]["cloud_events"][0]["slot_level"] == 2
    assert [1, 4] in look(save)["cloud_cells"]

    # Both sides are unseen. The two modifiers cancel, so the attack uses one d20.
    hit = spell_result(save, "hit", "cast", "chill-touch mage", 19, 4, 4, 1)
    assert "8 necrotic damage" in hit["message"] and "concentration breaks" in hit["message"]
    assert look(save)["cloud_cells"] == []


def fog_expiration(save):
    start_caster(save, 1)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "watch", "hold")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    position(save, "watch", 10, 4)
    spell_result(save, "fog", "cast", "fog-cloud 7,4")
    with sqlite3.connect(save) as db:
        clock, deadline = db.execute("SELECT seconds, concentration_until FROM play_state").fetchone()
        assert deadline == clock + 3600
        db.execute("UPDATE play_state SET seconds=concentration_until-6")
    expired = spell_result(save, "next-round", "enemy-turn", "")
    assert "holds position" in expired["message"]
    event, = expired["details"]["cloud_events"]
    assert event["type"] == "expired"
    assert look(save)["concentration"] is None and look(save)["cloud_cells"] == []


def cloudkill_drift_and_entry(save):
    start_caster(save, 11)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "watch", "hold")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    position(save, "watch", 9, 4)
    result = spell_result(save, "cloudkill", "cast", "cloudkill@6 9,4", 20, *([2] * 6))
    created, hit = result["details"]["cloud_events"]
    assert created["type"] == "created" and result["details"]["spell_slot_deltas"][5] == -1
    assert hit["trigger"] == "turn-start" and hit["target"] == "watch" and hit["saved"]
    assert hit["rolled_damage"] == 12 and hit["damage"] == 6 and hit["damage_type"] == "poison"
    drifted, = spell_result(save, "hold", "enemy-turn", "")["details"]["cloud_events"]
    assert drifted["type"] == "drifted" and drifted["from"] == [9, 4] and [drifted["x"], drifted["y"]] == [11, 4]
    assert [7, 4] in look(save)["cloud_cells"] and [6, 4] not in look(save)["cloud_cells"]

    result = spell_result(save, "enter", "step", "7,4", 20, *([2] * 6), 20)
    hit, = result["details"]["cloud_events"]
    assert hit["trigger"] == "entry" and hit["target"] == "worker" and hit["damage"] == 6
    assert look(save)["concentration"] == "Cloudkill"
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE encounter_fighter DROP COLUMN prone; PRAGMA user_version=37;")
    spell_result(save, "leave", "step", "6,4")
    result = spell_result(save, "reenter", "step", "7,4")
    assert result["rolls"] == [] and "cloud_events" not in result["details"]


def incendiary_cloud_cast_and_turn_end(save):
    start_caster(save, 15)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    run("npc-goal", save, "mage", "hold")
    run("npc-defense", save, "mage", "fire", "resistance")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 10, 4)
    result = spell_result(save, "incendiary", "cast", "incendiary-cloud 10,4", *([2] * 10), 20)
    created, hit = result["details"]["cloud_events"]
    assert created["spell"] == "incendiary-cloud" and result["details"]["spell_slot_deltas"][7] == -1
    assert hit["trigger"] == "cast" and hit["damage_type"] == "fire" and hit["damage"] == 5
    assert hit["save"] == "dex" and hit["saved"] and not actor_view(save, "mage")["visible_to_player"]
    result = spell_result(save, "hold", "enemy-turn", "", 1, *([1] * 10))
    hit, drifted = result["details"]["cloud_events"]
    assert hit["trigger"] == "turn-end" and not hit["saved"] and hit["damage"] == 5
    assert drifted["type"] == "drifted" and [drifted["x"], drifted["y"]] == [12, 4]


def wind_intercepts_drift(save):
    start_caster(save, 11)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 10, 9)
    spell_result(save, "step", "step", "3,2")
    spell_result(save, "gust", "cast", "gust-of-wind 15,2")
    result = spell_result(save, "cloudkill", "enemy-cast", "cloudkill 10,8")
    assert result["details"]["cloud_events"][0]["type"] == "created"
    assert [10, 8] in look(save)["cloud_cells"] and [10, 2] in look(save)["wind_cells"]
    result = spell_result(save, "wait", "end-turn", "")
    drifted, dispersed = result["details"]["cloud_events"]
    assert drifted["type"] == "drifted" and drifted["y"] == 6 and dispersed["type"] == "dispersed"
    assert look(save)["cloud_cells"] == []


def shove_into_cloudkill(save):
    start_caster(save, 9)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    run("npc-goal", save, "watch", "hold")
    run("npc-defense", save, "watch", "poison", "immunity")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    position(save, "watch", 6, 4)
    spell_result(save, "cloudkill", "cast", "cloudkill 11,4")
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "7,4")
    # Put the guard on the western lip of the freshly drifted cloud.
    position(save, "watch", 8, 4)
    result = spell_result(save, "shove", "shove", "watch", 20, 1, 1, *([8] * 5))
    pushed, = result["details"]["forced_moves"]
    hit, = result["details"]["cloud_events"]
    assert pushed["from"] == [8, 4] and pushed["to"] == [9, 4]
    assert hit["trigger"] == "entry" and hit["rolled_damage"] == 40 and hit["damage"] == 0


def saved_fog_upgrade(save):
    start_caster(save, 1)
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "watch", 19, 1)
    spell_result(save, "fog", "cast", "fog-cloud 7,4")
    before = look(save)
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE encounter_cloud DROP COLUMN entries; PRAGMA user_version=36;")
    after = look(save)
    assert before["cloud_cells"] == after["cloud_cells"] and after["concentration"] == "Fog Cloud"
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT entries FROM encounter_cloud").fetchone() == (0,)


def sleet_movement_and_wind(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    run("npc-goal", save, "mage", "hold")
    spell_result(save, "fight", "fight", "mage", 19, 1)
    position(save, "mage", 12, 4)
    spell_result(save, "ward", "cast", "shield-of-faith")
    spell_result(save, "end", "end-turn", "")
    result = spell_result(save, "sleet", "enemy-cast", "sleet-storm 7,4", 20, 1)
    created, check = result["details"]["cloud_events"]
    assert created["spell"] == "sleet-storm" and check["trigger"] == "turn-start"
    assert not check["fell"] and check["concentration_lost"]
    assert look(save)["concentration"] is None
    assert [3, 4] in look(save)["difficult_cells"] and [2, 4] not in look(save)["difficult_cells"]

    spell_result(save, "exit", "step", "2,4")
    assert actor_view(save, "worker")["movement_feet"] == 25
    result = spell_result(save, "slip", "step", "3,4", 1)
    check, = result["details"]["cloud_events"]
    assert check["trigger"] == "entry" and check["fell"]
    assert actor_view(save, "worker")["movement_feet"] == 15
    spell_result(save, "crawl", "step", "4,4")
    assert actor_view(save, "worker")["movement_feet"] == 0
    assert "needs half your speed" in play(save, "cannot-stand", "stand", "", fail=True)
    spell_result(save, "pause", "end-turn", "")
    result = spell_result(save, "wait", "enemy-turn", "")
    check, = result["details"]["cloud_events"]
    assert check["dex_total"] is None and result["rolls"] == [] and actor_view(save, "worker")["prone"]
    result = spell_result(save, "stand", "stand", "")
    assert result["details"]["stand"] == {"actor": "worker", "movement_feet": 15}
    worker = actor_view(save, "worker")
    assert worker["movement_feet"] == 15 and not worker["prone"] and not worker["action_spent"]
    gust = spell_result(save, "gust", "cast", "gust-of-wind 15,4", 20)
    assert "cloud_events" not in gust["details"]
    assert [6, 4] in look(save)["difficult_cells"] and [6, 4] in look(save)["wind_cells"]


def sleet_breaks_npc_concentration(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "1", "0")
    spell_result(save, "fight", "fight", "mage", 1, 19)
    position(save, "mage", 11, 4)
    spell_result(save, "fog", "enemy-cast", "fog-cloud 11,4")
    result = spell_result(save, "sleet", "cast", "sleet-storm 11,4", 1, 1)
    created, check, ended = result["details"]["cloud_events"]
    assert check["fell"] and check["concentration_lost"]
    assert ended["spell"] == "fog-cloud" and ended["type"] == "condition-concentration-ended"
    assert actor_view(save, "mage")["prone"] and created["caster"] == "worker"
    result = spell_result(save, "stand", "enemy-stand", "")
    assert result["details"]["stand"]["movement_feet"] == 15
    assert not actor_view(save, "mage")["prone"] and actor_view(save, "mage")["current"]


def prone_attack_after_leaving_sleet(save):
    start_caster(save, 5)
    run("npc-add", save, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1")
    run("npc-add", save, "watch", "Guard", "Willowbank", "guard")
    spell_result(save, "fight", "fight", "mage,watch", 19, 10, 1)
    position(save, "mage", 12, 4)
    position(save, "watch", 1, 7)
    spell_result(save, "pass", "end-turn", "")
    spell_result(save, "sleet", "enemy-cast", "sleet-storm 7,4")
    spell_result(save, "wait", "enemy-turn", "", 1)
    spell_result(save, "crawl", "step", "2,4")
    assert actor_view(save, "worker")["prone"] and actor_view(save, "watch")["visible_to_player"]
    result = spell_result(save, "shoot", "shoot", "watch", 20, 1)
    assert "misses" in result["message"] and len(result["rolls"]) == 2


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-clouds-") as directory:
        root = Path(directory)
        fog_and_wind(root / "wind.sqlite")
        stinking_cloud_action_budget(root / "retch.sqlite")
        enemy_moves_while_retching(root / "immune.sqlite")
        upcast_fog_and_concentration(root / "upcast.sqlite")
        fog_expiration(root / "expiry.sqlite")
        cloudkill_drift_and_entry(root / "cloudkill.sqlite")
        incendiary_cloud_cast_and_turn_end(root / "incendiary.sqlite")
        wind_intercepts_drift(root / "intercept.sqlite")
        shove_into_cloudkill(root / "shove.sqlite")
        saved_fog_upgrade(root / "upgrade.sqlite")
        sleet_movement_and_wind(root / "sleet.sqlite")
        sleet_breaks_npc_concentration(root / "npc-focus.sqlite")
        prone_attack_after_leaving_sleet(root / "prone-attack.sqlite")
    print("Cloud area effects, difficult terrain, prone, wind, concentration, and save upgrades passed.")
