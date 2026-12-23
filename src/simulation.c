#include "game_internal.h"

#include <stdio.h>
#include <string.h>

bool td_simulation_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "CREATE TABLE encounter_opening ("
        " encounter_id INTEGER PRIMARY KEY REFERENCES encounter(id) ON DELETE CASCADE,"
        " command_id TEXT NOT NULL UNIQUE);"
        "CREATE TABLE npc_journey ("
        " npc_id TEXT PRIMARY KEY REFERENCES npc_combatant(id),"
        " origin TEXT NOT NULL REFERENCES world_record(id),"
        " destination TEXT NOT NULL REFERENCES world_record(id),"
        " departure INTEGER NOT NULL, arrival INTEGER NOT NULL CHECK(arrival>departure),"
        " travelling INTEGER NOT NULL CHECK(travelling IN (0,1)), opening TEXT NOT NULL);"
        "CREATE TABLE witness_report ("
        " opening TEXT NOT NULL, witness TEXT NOT NULL REFERENCES npc_combatant(id),"
        " location TEXT NOT NULL REFERENCES world_record(id), seconds INTEGER NOT NULL,"
        " took_part INTEGER NOT NULL CHECK(took_part IN (0,1)), PRIMARY KEY(opening,witness));"
        "INSERT INTO encounter_opening(encounter_id,command_id)"
        " SELECT e.id,g.id FROM encounter e JOIN game_event g ON g.sequence="
        " (SELECT max(sequence) FROM game_event WHERE action='fight');"
        "PRAGMA user_version=7;";
    return td_execute(db, sql, error);
}

bool td_witness_opening(sqlite3 *db, const TdPlayState *state, const char *id, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "INSERT INTO encounter_opening VALUES(1,?1)", error)) return false;
    td_bind_text(statement, 1, id);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    const char *sql =
        "INSERT INTO witness_report(opening,witness,location,seconds,took_part)"
        " SELECT ?1,n.id,n.location_id,?3,f.npc_id IS NOT NULL"
        " FROM npc_combatant n LEFT JOIN encounter_fighter f ON f.npc_id=n.id"
        " WHERE n.location_id=?2 AND n.hp>0 AND n.petrified=0 AND (n.rat=0 OR f.npc_id IS NOT NULL)"
        " AND (f.npc_id IS NOT NULL OR NOT" TD_SCOUT_REMOTE ")"
        " AND NOT EXISTS (SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id AND j.travelling=1)";
    if (!ok || !td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, state->location_id);
    sqlite3_bind_int(statement, 3, state->seconds);
    ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_witnesses(TdCampaign *campaign, const char *id, TdWitnessVisitor visit, void *context,
                       TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT w.seconds,l.title,n.name,w.took_part FROM witness_report w"
        " JOIN npc_combatant n ON n.id=w.witness JOIN world_record l ON l.id=w.location"
        " WHERE ?1='' OR w.witness=?1 ORDER BY w.seconds,w.opening,n.name,n.id";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        visit(context, sqlite3_column_int(statement, 0), td_column_text(statement, 1),
              td_column_text(statement, 2), sqlite3_column_int(statement, 3)
              ? "Took part when fighting broke out." : "Was nearby when fighting broke out.");
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Could not read witness records: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_ask_witness(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    TdNpc npc;
    bool found;
    const char *id = dice->command->target;
    if (!td_npc_load(db, id, &npc, &found, error)) return false;
    bool together;
    if (!td_scout_together(db, id, &together, error)) return false;
    if (!together || !found || npc.travelling || !npc.hp || npc.petrified || npc.rat || npc.natural_kind || strcmp(npc.location_id, state->location_id)) {
        return td_fail(error, "There is nobody here by that ID to ask.");
    }
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT l.title,w.took_part FROM witness_report w JOIN world_record l ON l.id=w.location"
        " WHERE w.witness=?1 ORDER BY w.seconds DESC,w.rowid DESC LIMIT 1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    int status = sqlite3_step(statement);
    if (status == SQLITE_ROW) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s says, \"I %s when a fight broke out in %s.\"",
                 npc.name, sqlite3_column_int(statement, 1) ? "was in it" : "was nearby", td_column_text(statement, 0));
    } else if (status == SQLITE_DONE) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s has no fight to tell you about.", npc.name);
    }
    bool ok = status == SQLITE_ROW || status == SQLITE_DONE || td_fail(error, "Could not read the witness report.");
    sqlite3_finalize(statement);
    return ok;
}

static bool schedule(sqlite3 *db, const char *id, const char *destination, int delay, bool reinforce,
                     TdError *error)
{
    TdNpc npc;
    bool found;
    if (!td_npc_load(db, id, &npc, &found, error)) return false;
    if (!found || npc.familiar_walk || !npc.hp || npc.petrified || npc.travelling)
        return td_fail(error, "A journey needs a living NPC who can travel.");
    char location[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME + 1];
    int duration;
    if (!td_route(db, npc.location_id, destination, location, title, error)
        || !td_route_seconds(db,npc.location_id,location,&duration,error)
        || !td_scene_route(db,npc.location_id,location,error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO npc_journey(npc_id,origin,destination,departure,arrival,travelling,opening)"
        " SELECT ?1,?2,?3,p.seconds+?4,p.seconds+?4+?5,?4=0,COALESCE(e.command_id,'')"
        " FROM play_state p LEFT JOIN encounter_opening e ON ?6 AND p.location_id=?3"
        " WHERE p.id=1 AND (NOT ?6 OR e.command_id IS NOT NULL)"
        " AND NOT EXISTS(SELECT 1 FROM travel_party WHERE npc_id=?1"
        " AND (following OR ?6 OR ?4<>0 OR p.location_id=?2"
        " OR NOT EXISTS(SELECT 1 FROM travel_separation WHERE npc_id=?1)))"
        " AND p.seconds<=2147483647-?4-?5"
        " AND (?4>0 OR NOT EXISTS (SELECT 1 FROM encounter_fighter WHERE npc_id=?1 AND active=1))"
        " ON CONFLICT(npc_id) DO UPDATE SET origin=excluded.origin,destination=excluded.destination,"
        " departure=excluded.departure,arrival=excluded.arrival,travelling=excluded.travelling,opening=excluded.opening";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, npc.location_id);
    td_bind_text(statement, 3, location);
    sqlite3_bind_int(statement, 4, delay);
    sqlite3_bind_int(statement, 5, duration);
    sqlite3_bind_int(statement, 6, reinforce);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "That journey is unavailable at the current time or encounter."));
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_npc_schedule(TdCampaign *campaign, const char *id, const char *destination, int delay,
                           bool reinforce, TdError *error)
{
    if (delay < 0 || !destination[0]) return td_fail(error, "Give a destination and a nonnegative departure delay.");
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    return td_close_transaction(db, schedule(db, id, destination, delay, reinforce, error), error);
}

bool td_support_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE npc_support ("
        " caller TEXT NOT NULL REFERENCES npc_combatant(id),"
        " responder TEXT NOT NULL REFERENCES npc_combatant(id),"
        " PRIMARY KEY(caller,responder), CHECK(caller<>responder));"
        "CREATE TABLE reinforcement_call ("
        " opening TEXT NOT NULL REFERENCES encounter_opening(command_id) ON DELETE CASCADE,"
        " caller TEXT NOT NULL REFERENCES npc_combatant(id), PRIMARY KEY(opening,caller));", error);
}

bool td_game_npc_support(TdCampaign *campaign, const char *caller, const char *responder, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO npc_support(caller,responder)"
        " SELECT c.id,r.id FROM npc_combatant c JOIN npc_combatant r ON r.id=?2"
        " WHERE c.id=?1 AND c.id<>r.id AND c.rat=0 AND r.rat=0 AND c.natural_kind=0 AND r.natural_kind=0 AND c.side=r.side"
        " AND NOT EXISTS(SELECT 1 FROM familiar_bond WHERE spirit IN (c.id,r.id))"
        " ON CONFLICT(caller,responder) DO UPDATE SET responder=excluded.responder";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, caller);
    td_bind_text(statement, 2, responder);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "Support requires two distinct NPCs who can coordinate."));
    sqlite3_finalize(statement);
    return ok;
}

bool td_call_for_help(sqlite3 *db, const TdPlayState *state, const TdNpc *caller, TdPlayDice *dice,
                      bool *called, TdError *error)
{
    *called = false;
    sqlite3_stmt *statement = NULL;
    const char *candidate =
        "SELECT n.id,n.name,n.location_id,e.command_id FROM npc_support s"
        " JOIN npc_combatant n ON n.id=s.responder JOIN world_record place ON place.id=n.location_id"
        " JOIN encounter_opening e ON e.encounter_id=1"
        " WHERE s.caller=?1 AND n.side=?4 AND n.hp>0 AND n.petrified=0 AND (n.location_id=?2 OR EXISTS"
        " (SELECT 1 FROM json_each(place.body,'$.connections') WHERE value=?3))"
        " AND NOT EXISTS (SELECT 1 FROM water_channel WHERE origin=n.location_id AND destination=?2)"
        " AND NOT EXISTS (SELECT 1 FROM pressure_plate WHERE a=min(n.location_id,?2) AND b=max(n.location_id,?2))"
        " AND NOT EXISTS (SELECT 1 FROM reinforcement_call c WHERE c.opening=e.command_id AND c.caller=s.caller)"
        " AND NOT EXISTS (SELECT 1 FROM travel_party WHERE npc_id=n.id)"
        " AND NOT EXISTS (SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id)"
        " AND NOT EXISTS (SELECT 1 FROM encounter_fighter f WHERE f.npc_id=n.id)"
        " ORDER BY n.location_id=?2 DESC,n.id LIMIT 1";
    if (!td_prepare(db, &statement, candidate, error)) return false;
    td_bind_text(statement, 1, caller->id);
    td_bind_text(statement, 2, state->location_id);
    td_bind_text(statement, 3, state->place);
    sqlite3_bind_int(statement, 4, caller->side);
    int status = sqlite3_step(statement);
    char id[TD_MAX_ACTOR_ID + 1], name[TD_MAX_NAME + 1], origin[TD_LOCATION_ID_SIZE], opening[TD_MAX_ACTOR_ID + 1];
    if (status == SQLITE_ROW) {
        snprintf(id, sizeof id, "%s", td_column_text(statement, 0));
        snprintf(name, sizeof name, "%s", td_column_text(statement, 1));
        snprintf(origin, sizeof origin, "%s", td_column_text(statement, 2));
        snprintf(opening, sizeof opening, "%s", td_column_text(statement, 3));
    }
    sqlite3_finalize(statement);
    if (status == SQLITE_DONE) return true;
    if (status != SQLITE_ROW) return td_fail(error, "Could not find backup: %s", sqlite3_errmsg(db));
    int delay = 6;
    if (strcmp(origin,state->location_id) && !td_route_seconds(db,origin,state->location_id,&delay,error)) return false;
    if (state->seconds>INT32_MAX-delay) return td_fail(error,"Reinforcement exceeds the campaign clock.");
    const char *dispatch =
        "INSERT INTO npc_journey(npc_id,origin,destination,departure,arrival,travelling,opening)"
        " VALUES(?1,?2,?3,?4,?5,1,?6)";
    if (!td_prepare(db, &statement, dispatch, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, origin);
    td_bind_text(statement, 3, state->location_id);
    sqlite3_bind_int(statement, 4, state->seconds);
    sqlite3_bind_int(statement, 5, state->seconds + delay);
    td_bind_text(statement, 6, opening);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (!ok || !td_prepare(db, &statement, "INSERT INTO reinforcement_call VALUES(?1,?2)", error)) return false;
    td_bind_text(statement, 1, opening);
    td_bind_text(statement, 2, caller->id);
    ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (!ok) return false;
    *called = true;
    snprintf(dice->result->message, sizeof dice->result->message, "%s calls for help. %s is on the way.",
             caller->name, name);
    return true;
}

static bool advance_departures(sqlite3 *db, int seconds, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *cancel =
        "DELETE FROM npc_journey WHERE travelling=0 AND departure<=?1 AND EXISTS"
        " (SELECT 1 FROM npc_combatant n WHERE n.id=npc_journey.npc_id AND (n.hp=0 OR n.petrified OR n.location_id<>npc_journey.origin"
        " OR EXISTS (SELECT 1 FROM encounter_fighter f WHERE f.npc_id=n.id AND f.active=1)))";
    if (!td_prepare(db, &statement, cancel, error)) return false;
    sqlite3_bind_int(statement, 1, seconds);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (!ok || !td_prepare(db, &statement, "UPDATE npc_journey SET travelling=1 WHERE departure<=?1 AND travelling=0",
                           error)) return false;
    sqlite3_bind_int(statement, 1, seconds);
    ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool finish_arrival(sqlite3 *db, const char *id, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *arrive =
        "UPDATE npc_combatant SET location_id=(SELECT destination FROM npc_journey WHERE npc_id=?1)"
        " WHERE id=?1 AND hp>0";
    if (!td_prepare(db, &statement, arrive, error)) return false;
    td_bind_text(statement, 1, id);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (!ok || !td_jobs_arrival(db, id, error)
        || !td_prepare(db, &statement, "DELETE FROM npc_journey WHERE npc_id=?1", error)) return false;
    td_bind_text(statement, 1, id);
    ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool advance_arrivals(sqlite3 *db, int seconds, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    for (;;) {
        sqlite3_stmt *statement = NULL;
        const char *due =
            "SELECT npc_id,opening,origin FROM npc_journey WHERE travelling=1 AND arrival<=?1 ORDER BY arrival,npc_id LIMIT 1";
        if (!td_prepare(db, &statement, due, error)) return false;
        sqlite3_bind_int(statement, 1, seconds);
        int status = sqlite3_step(statement);
        char id[TD_MAX_ACTOR_ID + 1], opening[TD_MAX_ACTOR_ID + 1], origin[TD_LOCATION_ID_SIZE];
        if (status == SQLITE_ROW) {
            snprintf(id, sizeof id, "%s", td_column_text(statement, 0));
            snprintf(opening, sizeof opening, "%s", td_column_text(statement, 1));
            snprintf(origin, sizeof origin, "%s", td_column_text(statement, 2));
        }
        sqlite3_finalize(statement);
        if (status == SQLITE_DONE) return true;
        if (status != SQLITE_ROW) return td_fail(error, "Could not read arriving NPCs: %s", sqlite3_errmsg(db));
        if (!finish_arrival(db, id, error)) return false;
        if (opening[0] && !td_encounter_reinforce(db, state, opening, id, origin, dice, error)) return false;
    }
}

static bool next_world_event(sqlite3 *db, int *seconds, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT min(seconds) FROM (SELECT CASE WHEN travelling THEN arrival ELSE departure END AS seconds"
        " FROM npc_journey UNION ALL SELECT offer_until FROM delivery_job WHERE status='open'"
        " UNION ALL SELECT due FROM festival_cart WHERE due>=0)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    bool ok = sqlite3_step(statement) == SQLITE_ROW
        || td_fail(error, "Could not read the next world event: %s", sqlite3_errmsg(db));
    if (ok) *seconds = sqlite3_column_type(statement, 0) == SQLITE_NULL ? -1 : sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    return ok;
}

bool td_world_tick(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    if (!td_contagion_prune_clock(db, state->seconds, error)) return false;
    for (;;) {
        int next;
        if (!next_world_event(db, &next, error)) return false;
        if (next < 0 || next > state->seconds) return true;
        if (!advance_arrivals(db, next, state, dice, error) || !advance_departures(db, next, error)
            || !td_jobs_tick(db, next, error) || !td_festival_tick(db, next, error)) return false;
    }
}
