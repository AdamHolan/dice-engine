#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool td_zones_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "ALTER TABLE play_state ADD slots_two INTEGER NOT NULL DEFAULT 0 CHECK(slots_two BETWEEN 0 AND 3);"
        "UPDATE play_state SET slots_two=CASE WHEN a.level>=4 THEN 3 WHEN a.level=3 THEN 2 ELSE 0 END"
        " FROM actor a WHERE a.id=play_state.actor_id AND EXISTS"
        " (SELECT 1 FROM game_event g WHERE g.actor_id=a.id AND g.action='start' AND g.target='caster');"
        "ALTER TABLE npc_combatant ADD radiant_defense INTEGER NOT NULL DEFAULT 0 CHECK(radiant_defense BETWEEN 0 AND 3);"
        "ALTER TABLE encounter ADD zone_used INTEGER NOT NULL DEFAULT 0 CHECK(zone_used IN (0,1));"
        "CREATE TABLE moonbeam ("
        " owner INTEGER PRIMARY KEY REFERENCES play_state(id) ON DELETE CASCADE,"
        " location TEXT NOT NULL REFERENCES world_record(id),"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " level INTEGER NOT NULL CHECK(level BETWEEN 2 AND 3),"
        " save_success_numerator INTEGER NOT NULL DEFAULT 1 CHECK(save_success_numerator IN (0,1)),"
        " save_success_denominator INTEGER NOT NULL DEFAULT 2 CHECK(save_success_denominator IN (1,2)),"
        " roll_pool_guard INTEGER NOT NULL DEFAULT 0 CHECK(roll_pool_guard BETWEEN 0 AND 2));";
    return td_execute(db, sql, error);
}

bool td_zone_active(const TdPlayState *state)
{
    return state->zone.level && td_active_concentration(state) == TD_MOONBEAM;
}

bool td_gust_active(const TdPlayState *state)
{
    return td_active_concentration(state) == TD_GUST_OF_WIND && (state->zone.dx || state->zone.dy);
}

bool td_cast_origin_load(sqlite3_stmt *row, int column, TdCastOrigin *origin)
{
    if (sqlite3_column_type(row, column) == SQLITE_NULL) {
        origin->id[0] = '\0';
        return true;
    }
    const char *id = td_column_text(row, column);
    if (!td_valid_id(id) || (size_t)sqlite3_column_bytes(row, column) != strlen(id)) return false;
    strcpy(origin->id, id);
    return true;
}

bool td_zone_load(sqlite3 *db, TdPlayState *state, TdError *error)
{
    TdZone *zone = &state->zone;
    *zone = (TdZone){0};
    sqlite3_stmt *statement = NULL;
    bool gust = state->concentration == TD_GUST_OF_WIND;
    const char *sql = gust ? "SELECT dx,dy,level FROM gust_of_wind WHERE owner=1"
                          : "SELECT x,y,level,location,save_success_numerator,save_success_denominator,roll_pool_guard,origin_cast_id"
                            " FROM moonbeam WHERE owner=1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int status = sqlite3_step(statement);
    if (status == SQLITE_ROW) {
        zone->level = sqlite3_column_int(statement, 2);
        if (gust) {
            zone->dx = sqlite3_column_int(statement, 0);
            zone->dy = sqlite3_column_int(statement, 1);
        } else {
            zone->x = sqlite3_column_int(statement, 0);
            zone->y = sqlite3_column_int(statement, 1);
            snprintf(zone->location, sizeof zone->location, "%s", td_column_text(statement, 3));
            zone->save_success_numerator = sqlite3_column_int(statement, 4);
            zone->save_success_denominator = sqlite3_column_int(statement, 5);
            zone->roll_pool_guard = sqlite3_column_int(statement, 6);
            if (!td_cast_origin_load(statement, 7, &zone->origin)) {
                sqlite3_finalize(statement);
                return td_fail(error, "Invalid saved Moonbeam cast ID.");
            }
        }
    }
    bool ok = status == SQLITE_ROW || status == SQLITE_DONE
        || td_fail(error, "Could not load the spell area: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static bool save_gust(sqlite3 *db, const TdPlayState *state, TdError *error)
{
    if (!td_gust_active(state)) return td_execute(db, "DELETE FROM gust_of_wind WHERE owner=1", error);
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
        "INSERT INTO gust_of_wind VALUES(1,?1,?2,?3) ON CONFLICT(owner) DO UPDATE"
        " SET dx=excluded.dx,dy=excluded.dy,level=excluded.level", error)) return false;
    sqlite3_bind_int(statement, 1, state->zone.dx);
    sqlite3_bind_int(statement, 2, state->zone.dy);
    sqlite3_bind_int(statement, 3, state->zone.level);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_zone_save(sqlite3 *db, const TdPlayState *state, TdError *error)
{
    if (!save_gust(db, state, error)) return false;
    if (!td_zone_active(state)) return td_execute(db, "DELETE FROM moonbeam WHERE owner=1", error);
    sqlite3_stmt *statement = NULL;
    const char *sql = "INSERT INTO moonbeam(owner,location,x,y,level,save_success_numerator,save_success_denominator,roll_pool_guard,origin_cast_id)"
        " VALUES(1,?1,?2,?3,?4,?5,?6,?7,?8)"
        " ON CONFLICT(owner) DO UPDATE SET location=excluded.location,x=excluded.x,y=excluded.y,level=excluded.level,"
        "save_success_numerator=excluded.save_success_numerator,save_success_denominator=excluded.save_success_denominator,"
        "roll_pool_guard=excluded.roll_pool_guard,origin_cast_id=excluded.origin_cast_id";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state->zone.location);
    sqlite3_bind_int(statement, 2, state->zone.x);
    sqlite3_bind_int(statement, 3, state->zone.y);
    sqlite3_bind_int(statement, 4, state->zone.level);
    sqlite3_bind_int(statement, 5, state->zone.save_success_numerator);
    sqlite3_bind_int(statement, 6, state->zone.save_success_denominator);
    sqlite3_bind_int(statement, 7, state->zone.roll_pool_guard);
    td_bind_text(statement, 8, state->zone.origin.id[0] ? state->zone.origin.id : NULL);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_zone_profile_migrate(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT count(*) FROM pragma_table_info('moonbeam') WHERE name=?1", error))
        return false;
    const char *columns[] = {"save_success_numerator", "save_success_denominator"};
    const char *alters[] = {
        "ALTER TABLE moonbeam ADD COLUMN save_success_numerator INTEGER NOT NULL DEFAULT 1 CHECK(save_success_numerator IN (0,1));",
        "ALTER TABLE moonbeam ADD COLUMN save_success_denominator INTEGER NOT NULL DEFAULT 2 CHECK(save_success_denominator IN (1,2));"
    };
    bool ok = true;
    for (int i = 0; ok && i < 2; ++i) {
        td_bind_text(statement, 1, columns[i]);
        int status = sqlite3_step(statement);
        if (status != SQLITE_ROW) ok = td_fail(error, "Could not inspect the Moonbeam profile schema: %s", sqlite3_errmsg(db));
        else if (!sqlite3_column_int(statement, 0)) ok = td_execute(db, alters[i], error);
        sqlite3_reset(statement);
    }
    sqlite3_finalize(statement);
    return ok;
}

bool td_zone_roll_guard_migrate(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
        "SELECT count(*) FROM pragma_table_info('moonbeam') WHERE name='roll_pool_guard'", error)) return false;
    int status = sqlite3_step(statement);
    bool ok = status == SQLITE_ROW
        ? sqlite3_column_int(statement, 0) || td_execute(db,
            "ALTER TABLE moonbeam ADD COLUMN roll_pool_guard INTEGER NOT NULL DEFAULT 0 CHECK(roll_pool_guard BETWEEN 0 AND 2);",
            error)
        : td_fail(error, "Could not inspect the Moonbeam roll guard schema: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_zone_entries_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE encounter RENAME COLUMN zone_used TO previous_zone_used;"
        "ALTER TABLE encounter ADD zone_used INTEGER NOT NULL DEFAULT 0 CHECK(zone_used BETWEEN 0 AND 255);"
        "UPDATE encounter SET zone_used=CASE WHEN previous_zone_used<>0 THEN 1 << turn ELSE 0 END;"
        "ALTER TABLE encounter DROP COLUMN previous_zone_used;", error);
}

bool td_zone_contains(const TdPlayState *state, const TdEncounter *encounter, int x, int y)
{
    return td_zone_active(state) && !strcmp(state->location_id, state->zone.location)
        && td_board_distance(state->zone.x, state->zone.y, x, y) <= 1
        && encounter->terrain[y - 1][x - 1] != TD_WALL
        && td_board_line_of_effect(encounter, state->zone.x, state->zone.y, x, y);
}

bool td_gust_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS gust_of_wind ("
        " owner INTEGER PRIMARY KEY REFERENCES play_state(id) ON DELETE CASCADE,"
        " dx INTEGER NOT NULL CHECK(dx BETWEEN -14 AND 14), dy INTEGER NOT NULL CHECK(dy BETWEEN -8 AND 8),"
        " level INTEGER NOT NULL CHECK(level BETWEEN 2 AND 9), CHECK(dx<>0 OR dy<>0));"
        "ALTER TABLE encounter_fighter RENAME COLUMN bonus TO previous_bonus;"
        "ALTER TABLE encounter_fighter ADD bonus INTEGER NOT NULL DEFAULT 1 CHECK(bonus BETWEEN 0 AND 2);"
        "UPDATE encounter_fighter SET bonus=previous_bonus;"
        "ALTER TABLE encounter_fighter DROP COLUMN previous_bonus;", error);
}

static int rounded_offset(int numerator, int denominator)
{
    int shifted = 2 * numerator + denominator;
    int divisor = 2 * denominator;
    return shifted / divisor - (shifted < 0 && shifted % divisor != 0);
}

TdWindArea td_wind_area(const TdPlayState *state, const TdEncounter *encounter)
{
    TdWindArea wind = {0};
    if (!encounter->count || !encounter->fighters[0].active || !td_gust_active(state)) return wind;
    const TdFighter *caster = &encounter->fighters[0];
    wind.origin = (TdSquare){caster->x, caster->y};
    int dx = state->zone.dx, dy = state->zone.dy;
    int distance = td_board_distance(0, 0, dx, dy);
    wind.direction = (TdSquare){rounded_offset(dx, distance), rounded_offset(dy, distance)};
    TdSquare alongside = {rounded_offset(-dy, distance), wind.direction.x};
    wind.active = true;
    for (int lane = 0; lane < 2; ++lane) {
        for (int step = 1; step <= 12; ++step) {
            int x = wind.origin.x + rounded_offset(dx * step, distance) + lane * alongside.x;
            int y = wind.origin.y + rounded_offset(dy * step, distance) + lane * alongside.y;
            if (x < 1 || x > TD_BOARD_WIDTH || y < 1 || y > TD_BOARD_HEIGHT) continue;
            if (encounter->terrain[y - 1][x - 1] == TD_WALL
                || !td_board_line_of_effect(encounter, wind.origin.x, wind.origin.y, x, y)) break;
            wind.cells[y - 1][x - 1] = true;
        }
    }
    return wind;
}

int td_movement_step_cost(const TdEncounter *encounter, const TdWindArea *wind, int seat, TdSquare from, TdSquare to)
{
    int cost = encounter->fighters[seat].flying ? encounter->air_cost[to.y - 1][to.x - 1]
        : encounter->movement_cost[to.y - 1][to.x - 1];
    if (!cost) cost = 1;
    if (seat && wind->active && wind->cells[to.y - 1][to.x - 1]
        && td_board_distance(to.x, to.y, wind->origin.x, wind->origin.y)
           < td_board_distance(from.x, from.y, wind->origin.x, wind->origin.y)) cost *= 2;
    return cost + encounter->fighters[seat].prone;
}
