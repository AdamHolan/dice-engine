#define _POSIX_C_SOURCE 200809L
#include "internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Keep the historical SQL order explicit. Subsystems own their schema changes;
   this module owns fresh-save ordering, upgrades, backups and the final version.
   The caller owns BEGIN IMMEDIATE and commit/rollback. */

static bool read_integer(sqlite3 *db, const char *sql, int *result, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    bool ok = sqlite3_step(statement) == SQLITE_ROW;
    if (ok) *result = sqlite3_column_int(statement, 0);
    else td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static bool add_small_integer_column(sqlite3 *db, const char *table, const char *column, int maximum, TdError *error)
{
    char query[192], alter[192];
    snprintf(query, sizeof query, "SELECT count(*) FROM pragma_table_info('%s') WHERE name='%s'", table, column);
    snprintf(alter, sizeof alter, "ALTER TABLE %s ADD COLUMN %s INTEGER NOT NULL DEFAULT 0 CHECK(%s BETWEEN 0 AND %d);",
             table, column, column, maximum);
    int exists;
    return read_integer(db, query, &exists, error) && (exists || td_execute(db, alter, error));
}

/* The creating journal row is inserted after the area, in the same transaction.
   No reliable cast reference can be recovered for existing active areas. */
static bool add_cast_origin(sqlite3 *db, const char *table, TdError *error)
{
    char query[128], alter[320];
    snprintf(query, sizeof query, "SELECT count(*) FROM pragma_table_info('%s') WHERE name='origin_cast_id'", table);
    snprintf(alter, sizeof alter,
             "ALTER TABLE %s ADD COLUMN origin_cast_id TEXT"
             " CHECK(length(origin_cast_id) BETWEEN 1 AND %d AND origin_cast_id NOT GLOB '*[^a-zA-Z0-9_-]*')"
             " REFERENCES game_event(id) DEFERRABLE INITIALLY DEFERRED", table, TD_MAX_ACTOR_ID);
    int exists;
    return read_integer(db, query, &exists, error) && (exists || td_execute(db, alter, error));
}

static bool character_schema(sqlite3 *db, TdError *error)
{
    int has_stealth;
    /* Replace the original 0..5 species constraint without rebuilding the
       actor table or changing IDs referenced by history and active games. */
    int old;
    return read_integer(db, "SELECT instr(sql,'species BETWEEN 0 AND 5') FROM sqlite_master"
                            " WHERE type='table' AND name='actor'", &old, error)
        && (!old || td_execute(db, "ALTER TABLE actor RENAME COLUMN species TO original_species;"
                                  "ALTER TABLE actor ADD species INTEGER NOT NULL DEFAULT 0"
                                  " CHECK(species BETWEEN 0 AND 6);"
                                  "UPDATE actor SET species=original_species;"
                                  "ALTER TABLE actor DROP COLUMN original_species;", error))
        && td_execute(db, "CREATE TABLE IF NOT EXISTS starting_pack("
                          "actor_id TEXT PRIMARY KEY REFERENCES actor(id) ON DELETE CASCADE,"
                          "copper INTEGER NOT NULL, items TEXT NOT NULL)", error)
        && td_execute(db, "CREATE TABLE IF NOT EXISTS encounter_track("
            "encounter_id INTEGER NOT NULL REFERENCES encounter(id) ON DELETE CASCADE,"
            "observer INTEGER NOT NULL,target INTEGER NOT NULL,x INTEGER NOT NULL,y INTEGER NOT NULL,"
            "seen_round INTEGER NOT NULL,hidden INTEGER NOT NULL CHECK(hidden IN(0,1)),"
            "PRIMARY KEY(encounter_id,observer,target))", error)
        /* Older hidden pairs have no recoverable roll. Preserve hiding at a neutral DC. */
        && read_integer(db, "SELECT count(*) FROM pragma_table_info('encounter_track') WHERE name='stealth_total'",
                        &has_stealth, error)
        && (has_stealth || td_execute(db, "ALTER TABLE encounter_track ADD stealth_total INTEGER NOT NULL DEFAULT 10", error))
        && add_small_integer_column(db, "encounter_track", "located", 1, error)
        && add_small_integer_column(db, "encounter", "sneak_used", 1, error)
        && add_small_integer_column(db, "encounter_fighter", "help_ally", TD_FIGHTERS_MAX, error)
        && add_small_integer_column(db, "encounter_fighter", "help_target", TD_FIGHTERS_MAX, error)
        && add_small_integer_column(db, "encounter", "wrath_used", 1, error)
        && td_execute(db, "CREATE TABLE IF NOT EXISTS scout_position("
                      "npc TEXT PRIMARY KEY REFERENCES npc_combatant(id) ON DELETE CASCADE,"
                      "location TEXT NOT NULL,area TEXT NOT NULL,x INTEGER,y INTEGER,"
                      "FOREIGN KEY(location,area) REFERENCES scene_area(location,id) ON DELETE CASCADE);"
                      "CREATE TRIGGER IF NOT EXISTS scout_depart AFTER UPDATE OF location_id ON npc_combatant"
                      " WHEN OLD.location_id<>NEW.location_id BEGIN DELETE FROM scout_position WHERE npc=NEW.id; END;", error)
        && td_execute(db, "CREATE TABLE IF NOT EXISTS familiar_bond("
                      "owner TEXT PRIMARY KEY REFERENCES actor(id),spirit TEXT UNIQUE NOT NULL REFERENCES npc_combatant(id),"
                      "walk INTEGER NOT NULL CHECK(walk BETWEEN 1 AND 6),following INTEGER NOT NULL CHECK(following IN (0,1)))", error)
        && add_small_integer_column(db, "familiar_bond", "invisible", 1, error)
        && add_small_integer_column(db, "encounter_fighter", "extra_movement", 24, error)
        && td_execute(db, "CREATE TABLE IF NOT EXISTS vessel_space("
                      "owner TEXT PRIMARY KEY REFERENCES actor(id),item INTEGER NOT NULL UNIQUE,"
                      "interior TEXT NOT NULL UNIQUE REFERENCES world_record(id),"
                      "outside TEXT REFERENCES world_record(id),until INTEGER NOT NULL DEFAULT 0,"
                      "spent INTEGER NOT NULL DEFAULT 0 CHECK(spent IN (0,1)),"
                      "CHECK((outside IS NULL AND until=0) OR (outside IS NOT NULL AND until>0 AND spent=1)))", error)
        && add_small_integer_column(db, "actor", "class_id", TD_ROGUE, error)
        && add_small_integer_column(db, "actor", "background", TD_MIDDLE_RING_URCHIN, error)
        && add_small_integer_column(db, "actor", "expertise", (1 << TD_SKILL_COUNT) - 1, error);
}

static bool add_movement_flags(sqlite3 *db, TdError *error)
{
    return add_small_integer_column(db, "encounter_fighter", "prone", 1, error)
        && add_small_integer_column(db, "encounter_fighter", "movement_halted", 1, error)
        && add_small_integer_column(db, "play_state", "caltrops_wound", 1, error)
        && add_small_integer_column(db, "npc_combatant", "caltrops_wound", 1, error);
}

static bool upgrade_to_v9(sqlite3 *db, TdError *error)
{
    return td_zones_migrate(db, error) && td_support_migrate(db, error) && td_rest_migrate(db, error)
        && td_execute(db, "PRAGMA user_version=9", error);
}

static bool grant_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS minor_illusion("
        "caster TEXT PRIMARY KEY REFERENCES actor(id),location TEXT NOT NULL,expires INTEGER NOT NULL,"
        "x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15),y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        "sound INTEGER NOT NULL CHECK(sound IN (0,1)),description TEXT NOT NULL CHECK(length(description) BETWEEN 1 AND 120),"
        "dc INTEGER NOT NULL CHECK(dc>0));"
        "CREATE TABLE IF NOT EXISTS illusion_discovery("
        "caster TEXT NOT NULL REFERENCES minor_illusion(caster) ON DELETE CASCADE,"
        "observer TEXT NOT NULL,PRIMARY KEY(caster,observer));"
        "CREATE TABLE IF NOT EXISTS temporary_hp("
        "actor TEXT PRIMARY KEY REFERENCES actor(id),points INTEGER NOT NULL CHECK(points>=0),"
        "expires INTEGER NOT NULL CHECK(expires>=0),cold INTEGER NOT NULL CHECK(cold>=0));"
        "CREATE TABLE IF NOT EXISTS spell_grants("
        "actor TEXT PRIMARY KEY REFERENCES actor(id),spent INTEGER NOT NULL CHECK(spent>=0),"
        "marked TEXT NOT NULL,ability INTEGER NOT NULL CHECK(ability BETWEEN 0 AND 5),"
        "transfer INTEGER NOT NULL CHECK(transfer IN (0,1)));", error);
}

static bool upgrade_existing_save(sqlite3 *db, int version, TdError *error)
{
    const char *path = sqlite3_db_filename(db, "main");
    char suffix[32];
    snprintf(suffix, sizeof suffix, ".v%d-backup.XXXXXX", version);
    char *snapshot = path ? malloc(strlen(path) + sizeof suffix) : NULL;
    if (!snapshot) return td_fail(error, "Unable to name the pre-migration save backup.");
    strcpy(snapshot, path);
    strcat(snapshot, suffix);
    int fd = mkstemp(snapshot);
    if (fd < 0) {
        free(snapshot);
        return td_fail(error, "Unable to create a pre-migration save backup: %s", strerror(errno));
    }
    close(fd);

    /* The caller holds the write reservation. A second connection can copy
       the committed version while concurrent writers wait for the upgrade. */
    sqlite3 *source = NULL, *destination = NULL;
    bool ok = sqlite3_open_v2(path, &source, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK
        && sqlite3_open_v2(snapshot, &destination, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_backup *backup = sqlite3_backup_init(destination, "main", source, "main");
        ok = backup != NULL;
        if (backup) {
            int step = sqlite3_backup_step(backup, -1);
            int finish = sqlite3_backup_finish(backup);
            ok = step == SQLITE_DONE && finish == SQLITE_OK;
        }
    }
    sqlite3_close(destination);
    sqlite3_close(source);
    if (!ok) {
        unlink(snapshot);
        td_fail(error, "Unable to back up the existing campaign before migrating it.");
    }
    free(snapshot);
    return ok && grant_schema(db,error) && (version != 1 || td_game_migrate(db, error))
        && (version >= 20 || td_scene_map_migrate(db, error))
        && td_scene_positions_migrate(db, error) && td_scene_damage_migrate(db, error)
        && (version >= 3 || td_encounter_migrate(db, error))
        && add_small_integer_column(db, "npc_combatant", "side", 1, error)
        && (version >= 4 || td_tactics_migrate(db, error))
        && (version >= 5 || td_terrain_migrate(db, error))
        && (version >= 6 || td_damage_migrate(db, error))
        && (version >= 21 || td_lightning_defense_migrate(db, error))
        && (version >= 22 || td_extended_spell_slots_migrate(db, error))
        && (version >= 27 || td_necrotic_defense_migrate(db, error))
        && (version >= 29 || td_acid_defense_migrate(db, error))
        && (version >= 30 || td_psychic_defense_migrate(db, error))
        && (version >= 34 || td_thunder_defense_migrate(db, error))
        && (version >= 36 || td_poison_defense_migrate(db, error))
        && (version >= 32 || td_petrified_migrate(db, error)) && add_movement_flags(db, error)
        && add_small_integer_column(db, "npc_combatant", "slashing_defense", 3, error)
        && (version >= 52 || td_conditions_migrate(db, version, error))
        && (version >= 53 || td_contagion_migrate(db, error))
        && (version >= 54 || td_condition_stun_migrate(db, error))
        && (version >= 28 || td_regeneration_migrate(db, error))
        && (version >= 7 || td_simulation_migrate(db, error))
        && (version >= 8 || td_jobs_migrate(db, error))
        && (version >= 9 || upgrade_to_v9(db, error))
        /* Festival and market upgrades load the zone while advancing the clock. */
        && (version < 9 || version >= 55 || td_zone_profile_migrate(db, error))
        && (version < 9 || version >= 59 || td_zone_roll_guard_migrate(db, error))
        && (version >= 82 || add_cast_origin(db, "moonbeam", error))
        && (version >= 17 || td_actor_effects_migrate(db, error))
        && (version >= 10 || td_festival_migrate(db, error))
        && (version >= 11 || td_market_migrate(db, error))
        && (version >= 12 || td_economy_migrate(db, error))
        && (version >= 13 || td_inventory_migrate(db, error)) && (version >= 15 || td_load_migrate(db, error))
        && (version >= 14 || td_ammo_migrate(db, error)) && (version >= 16 || td_gear_migrate(db, error))
        && (version >= 18 || td_targeted_effects_migrate(db, error))
        && (version >= 19 || td_scene_migrate(db, error))
        && (version >= 22 || td_seed_extended_spell_slots(db, error))
        && (version >= 51 || td_condition_concentration_migrate(db, error))
        && (version >= 52 || td_condition_concentration_laughter_migrate(db, error))
        && (version >= 33 || td_execute(db, "UPDATE encounter_fighter SET bonus=1 WHERE npc_id IS NOT NULL", error))
        && (version >= 34 || td_zone_entries_migrate(db, error))
        && (version >= 35 || td_gust_migrate(db, error))
        && (version >= 81 || td_areas_migrate(db, version, error))
        && (version >= 82 || add_cast_origin(db, "encounter_cloud", error))
        && td_scene_fire_migrate(db, error)
        && td_companions_migrate(db, error) && td_forms_migrate(db, error);
}

static bool initialize_game_schema(sqlite3 *db, TdError *error)
{
    return grant_schema(db,error) && td_game_migrate(db, error)
        && td_scene_map_migrate(db, error) && td_scene_positions_migrate(db, error) && td_scene_damage_migrate(db, error)
        && td_encounter_migrate(db, error) && add_small_integer_column(db, "npc_combatant", "side", 1, error)
        && td_tactics_migrate(db, error)
        && td_terrain_migrate(db, error) && td_damage_migrate(db, error) && td_lightning_defense_migrate(db, error)
        && td_extended_spell_slots_migrate(db, error) && td_necrotic_defense_migrate(db, error)
        && td_acid_defense_migrate(db, error) && td_psychic_defense_migrate(db, error) && td_thunder_defense_migrate(db, error)
        && td_poison_defense_migrate(db, error)
        && td_petrified_migrate(db, error) && add_movement_flags(db, error)
        && add_small_integer_column(db, "npc_combatant", "slashing_defense", 3, error)
        && td_conditions_migrate(db, 0, error) && td_contagion_migrate(db, error) && td_regeneration_migrate(db, error)
        && td_simulation_migrate(db, error) && td_jobs_migrate(db, error) && upgrade_to_v9(db, error)
        && add_cast_origin(db, "moonbeam", error) && td_actor_effects_migrate(db, error)
        && td_festival_migrate(db, error) && td_market_migrate(db, error) && td_economy_migrate(db, error)
        && td_inventory_migrate(db, error) && td_load_migrate(db, error)
        && td_ammo_migrate(db, error) && td_gear_migrate(db, error) && td_targeted_effects_migrate(db, error)
        && td_scene_migrate(db, error) && td_condition_concentration_migrate(db, error)
        && td_zone_entries_migrate(db, error) && td_gust_migrate(db, error)
        && td_areas_migrate(db, 0, error) && add_cast_origin(db, "encounter_cloud", error)
        && td_scene_fire_migrate(db, error)
        && td_companions_migrate(db, error) && td_forms_migrate(db, error);
}

bool td_save_migrate(sqlite3 *db, int from_version, TdError *error)
{
    if (from_version < 0 || from_version >= TD_SAVE_VERSION)
        return td_fail(error, "Invalid source version for campaign migration.");
    bool ok = from_version ? upgrade_existing_save(db, from_version, error)
                           : initialize_game_schema(db, error);
    if (ok && from_version >= 52) ok = td_condition_concentration_migrate(db, error);
    if (ok) ok = character_schema(db, error);
    if (ok) ok = td_execute(db,
        "CREATE TABLE IF NOT EXISTS travel_party ("
        " npc_id TEXT PRIMARY KEY NOT NULL REFERENCES npc_combatant(id),"
        " following INTEGER NOT NULL CHECK(following IN (0,1)))", error);
    if (ok) ok = add_small_integer_column(db, "npc_combatant", "natural_kind", TD_FORM_GIANT_RAT, error);
    if (ok) ok = td_service_schema(db,error);
    if (ok) ok = td_expedition_schema(db,error);
    if (ok && !from_version) ok = td_expedition_import(db,error);
    if (ok) ok = td_water_schema(db,error);
    if (ok && !from_version) ok = td_water_import(db,error);
    if (ok) ok = td_pressure_schema(db,error);
    if (ok && !from_version) ok = td_pressure_import(db,error);
    if (ok) ok = td_lot_schema(db,error);
    char pragma[64];
    snprintf(pragma, sizeof pragma, "PRAGMA user_version=%d", TD_SAVE_VERSION);
    return ok && td_execute(db, pragma, error);
}
