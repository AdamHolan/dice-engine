"""Play the Willowbank job through independent invocations of the terminal client."""

import concurrent.futures
from pathlib import Path
import sqlite3
import tempfile

from smoke import BUNDLE, run


def start(save, *, strength="14", wisdom="12", constitution="14"):
    run("init", save, BUNDLE)
    run("actor-add", save, "worker", "Test worker", "1", strength, "14", constitution,
        "10", wisdom, "10", "perception")
    assert "Mara Venn is hiring" in play(save, "arrival", "start")


def play(save, command_id, *args, fail=False):
    return run("play", save, command_id, "worker", *args, fail=fail)


def remove_condition_schema(db):
    db.executescript("DROP TABLE recurring_heal; DROP TABLE encounter_condition; ALTER TABLE encounter DROP COLUMN action_spent;"
                     " ALTER TABLE npc_combatant DROP COLUMN necrotic_defense; ALTER TABLE npc_combatant DROP COLUMN acid_defense; ALTER TABLE npc_combatant DROP COLUMN psychic_defense; ALTER TABLE npc_combatant DROP COLUMN thunder_defense; ALTER TABLE npc_combatant DROP COLUMN poison_defense; ALTER TABLE play_state DROP COLUMN petrified; ALTER TABLE npc_combatant DROP COLUMN petrified;")


def remove_extended_spell_schema(db):
    remove_condition_schema(db)
    db.executescript("DROP TABLE unprepared_spell; ALTER TABLE play_state DROP COLUMN higher_slots;"
                     " ALTER TABLE npc_combatant DROP COLUMN higher_slots;"
                     " ALTER TABLE npc_combatant DROP COLUMN second_slots;"
                     " ALTER TABLE npc_combatant DROP COLUMN cold_defense;")


def remove_area_spell_schema(db):
    remove_extended_spell_schema(db)
    db.execute("ALTER TABLE npc_combatant DROP COLUMN lightning_defense")


def remove_scene_map_schema(db):
    remove_area_spell_schema(db)
    db.executescript("DROP TABLE scene_prop_position; DROP TABLE scene_feature; DROP TABLE scene_placement; DROP TABLE scene_entrance;"
                     " DROP TABLE scene_link; DROP TABLE scene_area; DROP TABLE scene_map;")


def remove_targeted_effects_schema(db):
    remove_scene_map_schema(db)
    db.executescript("DROP TABLE scene_prop_fire; DROP TABLE scene_prop_damage;"
                     " DROP TABLE scene_prop; DROP TABLE scene; DROP TABLE opened_scene;")
    db.executescript("DROP TABLE spell_consent; DROP TABLE actor_effect; ALTER TABLE game_event DROP COLUMN details;")


def remove_effects_schema(db):
    remove_targeted_effects_schema(db)
    db.executescript("ALTER TABLE actor DROP COLUMN species;"
                     "ALTER TABLE play_state DROP COLUMN concentration_kind;")


def remove_gear_schema(db):
    remove_effects_schema(db)
    db.execute("DROP TABLE actor_equipment")


def remove_load_schema(db):
    remove_gear_schema(db)
    db.executescript("DROP TABLE load_rules; ALTER TABLE inventory DROP COLUMN weight_lb;"
                     "ALTER TABLE inventory DROP COLUMN pack_weight_lb;")


def remove_ammo_schema(db):
    remove_load_schema(db)
    db.executescript("DROP TABLE encounter_ammo; DROP TABLE ammo_rules;"
                     "DELETE FROM market_stock WHERE vendor='orren' AND id='arrows';")


def remove_inventory_schema(db):
    remove_ammo_schema(db)
    db.executescript("ALTER TABLE inventory RENAME TO inventory_v13;"
                     "CREATE TABLE inventory (name TEXT PRIMARY KEY, quantity INTEGER NOT NULL CHECK(quantity>0),"
                     " catalog_name TEXT NOT NULL DEFAULT '', worth INTEGER NOT NULL DEFAULT 0,"
                     " treasure INTEGER NOT NULL DEFAULT 0);"
                     "INSERT INTO inventory(rowid,name,quantity,catalog_name,worth,treasure)"
                     " SELECT id,name,quantity,catalog_name,worth,treasure FROM inventory_v13 WHERE unidentified=0;"
                     "DROP TABLE inventory_v13;")


def remove_economy_schema(db):
    remove_inventory_schema(db)
    db.executescript("DROP TABLE market_haggle;"
                     "ALTER TABLE market_vendor DROP COLUMN markup;"
                     "ALTER TABLE market_vendor DROP COLUMN size;"
                     "ALTER TABLE inventory DROP COLUMN catalog_name;"
                     "ALTER TABLE inventory DROP COLUMN worth;"
                     "ALTER TABLE inventory DROP COLUMN treasure;")


def remove_market_schema(db):
    remove_economy_schema(db)
    db.executescript("DROP TABLE market_stock; DROP TABLE market_vendor;"
                     "DELETE FROM delivery_job WHERE id='gate-manifest';"
                     "ALTER TABLE delivery_job DROP COLUMN offer_from;"
                     "DELETE FROM npc_journey WHERE npc_id IN ('nell','orren','gate-factor','yard-porter');"
                     "DELETE FROM npc_purse WHERE npc_id IN ('nell','orren','gate-factor','yard-porter');"
                     "DELETE FROM npc_combatant WHERE id IN ('nell','orren','gate-factor','yard-porter');"
                     "UPDATE world_record SET body=json_remove(body,'$.connections[1]')"
                     " WHERE id='location/native/treedale-south-gate';"
                     "DELETE FROM world_record WHERE id IN ('location/native/gate-market','location/native/carters-yard');")


def remove_festival_schema(db):
    remove_market_schema(db)
    db.executescript("DROP TABLE festival_cart;"
                     "DELETE FROM npc_journey WHERE npc_id LIKE 'willowbank-festival-%';"
                     "DELETE FROM npc_purse WHERE npc_id LIKE 'willowbank-festival-%';"
                     "DELETE FROM npc_combatant WHERE id LIKE 'willowbank-festival-%';"
                     "UPDATE world_record SET body=json_remove(body,'$.connections[1]')"
                     " WHERE kind='location' AND title='South Road';"
                     "DELETE FROM world_record WHERE id='location/native/treedale-south-gate';")


def remove_zones_schema(db):
    remove_festival_schema(db)
    db.executescript("DROP TABLE reinforcement_call; DROP TABLE npc_support; DROP TABLE moonbeam;"
                     "ALTER TABLE encounter DROP COLUMN zone_used;"
                     "ALTER TABLE npc_combatant DROP COLUMN radiant_defense;"
                     "ALTER TABLE play_state DROP COLUMN slots_two;"
                     "ALTER TABLE play_state DROP COLUMN hit_dice;"
                     "ALTER TABLE play_state DROP COLUMN last_long_rest;"
                     "ALTER TABLE play_state DROP COLUMN caster_loadout;")


def remove_simulation_schema(db):
    db.execute("DROP TABLE encounter_track")
    remove_zones_schema(db)
    db.executescript("DROP TABLE delivery_job; DROP TABLE npc_purse;"
                     "DROP TABLE witness_report; DROP TABLE npc_journey; DROP TABLE encounter_opening;")


def mistakes_then_peaceful_job(save):
    start(save)
    assert "no direct route" in play(save, "wrong-route", "move", "Orchard Ditch", fail=True)
    assert "2 sp now" in play(save, "contract", "accept")
    assert "(replayed)" in play(save, "contract", "accept")
    assert "already accepted" in play(save, "duplicate", "accept", fail=True)
    assert "secure the grain before reporting" in play(save, "premature", "report", fail=True)
    play(save, "to-granary", "move", "Willowbank Granary")
    assert "Find the rat's route" in play(save, "blind-seal", "secure", fail=True)
    assert "Passive Perception 13 against DC 12" in play(save, "tracks", "inspect")
    assert "rat bolts down the culvert" in play(save, "seal", "secure")
    assert "no rat" in play(save, "no-rat", "fight", fail=True)
    play(save, "to-mara", "move", "Willowbank")
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        reports = list(pool.map(lambda _: play(save, "pay", "report"), range(2)))
    assert sum("(replayed)" in output for output in reports) == 1
    assert all("remaining 4 sp" in output for output in reports)
    assert "already paid" in play(save, "next-pay", "report", fail=True)
    assert "different action" in play(save, "pay", "move", "Willowbank Cookhouse", fail=True)
    play(save, "to-supper", "move", "Willowbank Cookhouse")
    assert "2 cp" in play(save, "stew", "buy", "stew")
    assert "(replayed)" in play(save, "stew", "buy", "stew")
    inventory = run("inventory", save)
    assert "1 x Bowl of stew" in inventory and "1 x Quarterstaff" in inventory
    look = run("look", save)
    assert all(text in look for text in ("Willowbank Cookhouse", "0 gp, 6 sp, 0 cp",
                                         "17:45:00", "granary job paid"))
    assert run("journal", save).count("Mara checks the bins and pays") == 1
    assert run("journal", save).count("Esme serves") == 1
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT copper,stew_stock FROM play_state").fetchone() == (60, 5)
        assert db.execute("SELECT count(*) FROM encounter").fetchone() == (0,)
        assert db.execute("SELECT location_id FROM npc_combatant WHERE id='granary-rat'").fetchone() == (
            db.execute("SELECT id FROM world_record WHERE title='Orchard Ditch'").fetchone()
        )
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def combat_job(save):
    start(save, wisdom="9")
    play(save, "contract", "accept")
    play(save, "to-granary", "move", "Willowbank Granary")
    assert "Passive Perception 11" in play(save, "tracks", "inspect")
    assert "rat tracks" in play(save, "search", "search", "--dice", "12")
    assert "The rat acts first" in play(save, "combat", "fight", "--dice", "3", "10")
    assert "Combat with Giant Rat: opponent's turn" in run("look", save)
    assert "not your turn" in play(save, "too-early", "attack", "--dice", "20", "6", "6", fail=True)
    before = run("look", save)
    assert "Missing a manual d4 face" in play(save, "bite", "enemy-turn", "--dice", "13", fail=True)
    assert run("look", save) == before
    bite = play(save, "bite", "enemy-turn", "--dice", "13", "2")
    assert "hits for 4 damage" in bite and "HP 4/8" in run("look", save)
    assert "(replayed)" in play(save, "bite", "enemy-turn", "--dice", "13", "2")
    assert "HP 4/8" in run("look", save)
    assert "misses" in play(save, "miss", "attack", "--dice", "1")
    assert "misses" in play(save, "evade", "enemy-turn", "--dice", "2")
    win = play(save, "win", "attack", "--dice", "20", "3", "2")
    assert "critically hits for 7 damage" in win and "rat is defeated" in win
    play(save, "seal", "secure")
    play(save, "to-mara", "move", "Willowbank")
    play(save, "pay", "report")
    assert "granary job paid" in run("look", save)


def withdraw_and_find_wounded_rat(save):
    start(save)
    play(save, "to-granary", "move", "Willowbank Granary")
    play(save, "combat", "fight", "--dice", "18", "2")
    assert "hits for 4 damage" in play(save, "strike", "attack", "--dice", "13", "2")
    play(save, "miss", "enemy-turn", "--dice", "2")
    assert "disengage" in play(save, "retreat", "withdraw")
    assert "Exits: Willowbank Granary" in run("look", save)
    play(save, "return", "move", "Willowbank Granary")
    play(save, "second-fight", "fight", "--dice", "18", "2")
    assert "rat is defeated" in play(save, "finish", "attack", "--dice", "13", "1")


def migrate_existing_save(save):
    run("init", save, BUNDLE)
    run("actor-add", save, "old", "Old character", "1", "10", "10", "10", "10", "10", "10")
    run("check", save, "saved-roll", "old", "perception", "10", "--passive")
    with sqlite3.connect(save) as db:
        remove_simulation_schema(db)
        db.executescript("DROP TABLE battlefield_terrain; DROP TABLE encounter_fighter;"
                         " DROP TABLE encounter; DROP TABLE npc_combatant; DROP TABLE game_event;"
                         " DROP TABLE inventory; DROP TABLE play_state; PRAGMA user_version=1;")
    assert "saved-roll" in run("history", save)
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT name FROM actor").fetchone() == ("Old character",)
        assert db.execute("SELECT count(*) FROM game_event").fetchone() == (0,)
    backups = list(save.parent.glob(save.name + ".v1-backup.*"))
    assert len(backups) == 1 and backups[0].stat().st_mode & 0o777 == 0o600
    with sqlite3.connect(backups[0].as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (1,)
        assert db.execute("SELECT id FROM check_event").fetchone() == ("saved-roll",)


def missed_deadline(save):
    start(save)
    play(save, "contract", "accept")
    for turn in range(10):
        play(save, f"road-{turn}", "move", "South Road")
        play(save, f"back-{turn}", "move", "Willowbank")
    assert "18:00:00" in run("look", save)
    play(save, "to-granary", "move", "Willowbank Granary")
    play(save, "tracks", "inspect")
    play(save, "seal", "secure")
    play(save, "to-mara", "move", "Willowbank")
    assert "declines to pay" in play(save, "late", "report", fail=True)
    assert "2 sp, 2 cp" in run("look", save)


def migrate_active_encounter(save):
    start(save)
    play(save, "granary", "move", "Willowbank Granary")
    play(save, "fight", "fight", "--dice", "18", "2")
    play(save, "hit-rat", "attack", "--dice", "13", "2")
    with sqlite3.connect(save) as db:
        remove_simulation_schema(db)
        db.executescript("ALTER TABLE play_state ADD rat INTEGER NOT NULL DEFAULT 0;"
                         " ALTER TABLE play_state ADD rat_hp INTEGER NOT NULL DEFAULT 3;"
                         " ALTER TABLE play_state ADD fight INTEGER NOT NULL DEFAULT 2;"
                         " ALTER TABLE play_state DROP COLUMN slots_one;"
                         " ALTER TABLE play_state DROP COLUMN concentration_until;"
                         " ALTER TABLE play_state DROP COLUMN death_successes;"
                         " ALTER TABLE play_state DROP COLUMN death_failures;"
                         " ALTER TABLE play_state DROP COLUMN slots_three;"
                         " DROP TABLE battlefield_terrain; DROP TABLE encounter_fighter;"
                         " DROP TABLE encounter; DROP TABLE npc_combatant;"
                         " PRAGMA user_version=2;")
    assert "opponent's turn" in run("look", save)
    assert "Giant Rat (granary-rat) in Willowbank Granary\nHP 3/7" in run("npc", save, "granary-rat")
    play(save, "rat-miss", "enemy-turn", "--dice", "2")
    play(save, "leave", "withdraw")
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone() == (81,)
        assert db.execute("SELECT count(*) FROM encounter").fetchone() == (0,)
    backups = list(save.parent.glob(save.name + ".v2-backup.*"))
    assert len(backups) == 1 and backups[0].stat().st_mode & 0o777 == 0o600
    with sqlite3.connect(backups[0].as_uri() + "?mode=ro", uri=True) as db:
        assert db.execute("SELECT rat_hp,fight FROM play_state").fetchone() == (3, 2)


def main():
    with tempfile.TemporaryDirectory(prefix="treedale-willowbank-") as directory:
        folder = Path(directory)
        mistakes_then_peaceful_job(folder / "peaceful.sqlite")
        combat_job(folder / "combat.sqlite")
        withdraw_and_find_wounded_rat(folder / "withdraw.sqlite")
        migrate_existing_save(folder / "migrate.sqlite")
        migrate_active_encounter(folder / "migrate-fight.sqlite")
        missed_deadline(folder / "late.sqlite")
    print("Willowbank playthroughs passed.")


if __name__ == "__main__":
    main()
