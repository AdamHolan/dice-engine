#include "game_internal.h"

#include <stdio.h>
#include <string.h>

static const char *const job_actions[] = {"take-job", "decline-job", "deliver"};
enum { JOB_TAKE, JOB_DECLINE, JOB_DELIVER };

bool td_jobs_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "CREATE TABLE npc_purse (npc_id TEXT PRIMARY KEY REFERENCES npc_combatant(id),"
        " copper INTEGER NOT NULL CHECK(copper>=0));"
        "CREATE TABLE delivery_job ("
        " id TEXT PRIMARY KEY, title TEXT NOT NULL,"
        " issuer TEXT NOT NULL REFERENCES npc_combatant(id), rival TEXT NOT NULL REFERENCES npc_combatant(id),"
        " origin TEXT NOT NULL REFERENCES world_record(id), destination TEXT NOT NULL REFERENCES world_record(id),"
        " reward INTEGER NOT NULL CHECK(reward>0), offer_until INTEGER NOT NULL,"
        " status TEXT NOT NULL DEFAULT 'open'"
        " CHECK(status IN ('open','player','rival','delivered','rival-delivered','expired')));"
        "PRAGMA user_version=8;";
    return td_execute(db, sql, error);
}

bool td_game_npc_purse(TdCampaign *campaign, const char *id, int copper, TdError *error)
{
    if (copper < 0) return td_fail(error, "A purse cannot start with a negative balance.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO npc_purse(npc_id,copper) SELECT id,?2 FROM npc_combatant WHERE id=?1"
        " ON CONFLICT(npc_id) DO UPDATE SET copper=excluded.copper";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    sqlite3_bind_int(statement, 2, copper);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "No NPC with ID '%s'.", id));
    sqlite3_finalize(statement);
    return ok;
}

static bool offer_delivery(sqlite3 *db, const char *id, const char *title, const char *issuer,
                            const char *rival, const char *destination, int reward, int window,
                            TdError *error)
{
    TdNpc employer;
    bool found;
    if (!td_npc_load(db, issuer, &employer, &found, error)) return false;
    if (!found || !employer.hp || employer.travelling || employer.rat || employer.natural_kind) {
        return td_fail(error, "A delivery offer needs a living employer at a location.");
    }
    char to[TD_LOCATION_ID_SIZE], to_name[TD_MAX_NAME + 1];
    int duration;
    if (!td_route(db, employer.location_id, destination, to, to_name, error)
        || !td_route_seconds(db, employer.location_id, to, &duration, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *offer =
        "INSERT INTO delivery_job(id,title,issuer,rival,origin,destination,reward,offer_until)"
        " SELECT ?1,?2,?3,r.id,?5,?6,?7,p.seconds+?8 FROM play_state p JOIN npc_combatant r ON r.id=?4"
        " WHERE r.hp>0 AND r.rat=0 AND r.natural_kind=0 AND r.location_id=?5 AND p.seconds<=2147483647-?8-?9"
        " AND NOT EXISTS (SELECT 1 FROM npc_journey j WHERE j.npc_id=r.id AND j.travelling=1)";
    if (!td_prepare(db, &statement, offer, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, title);
    td_bind_text(statement, 3, issuer);
    td_bind_text(statement, 4, rival);
    td_bind_text(statement, 5, employer.location_id);
    td_bind_text(statement, 6, to);
    sqlite3_bind_int(statement, 7, reward);
    sqlite3_bind_int(statement, 8, window);
    sqlite3_bind_int(statement, 9, duration);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "Start play and place a living rival courier at the employer's location."));
    sqlite3_finalize(statement);
    return ok && td_npc_coins(db, issuer, -reward, "The employer cannot cover the promised reward.", error);
}

bool td_game_offer_delivery(TdCampaign *campaign, const char *id, const char *title, const char *issuer,
                            const char *rival, const char *destination, int reward, int window, TdError *error)
{
    if (!td_valid_id(id) || td_festival_job_id(id) || !title[0] || strlen(title) > TD_MAX_NAME || !destination[0]
        || !strcmp(issuer, rival) || reward <= 0 || window <= 0) return td_fail(error, "Invalid delivery offer.");
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    return td_close_transaction(db, offer_delivery(db, id, title, issuer, rival, destination, reward, window, error),
                                error);
}

static bool set_status(sqlite3 *db, const char *id, const char *status, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "UPDATE delivery_job SET status=?2 WHERE id=?1", error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, status);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool credit_reward(sqlite3 *db, const char *id, bool rival, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT CASE WHEN ?2 THEN rival ELSE issuer END,reward FROM delivery_job WHERE id=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    sqlite3_bind_int(statement, 2, rival);
    int row = sqlite3_step(statement);
    char recipient[TD_MAX_ACTOR_ID + 1];
    int reward = 0;
    if (row == SQLITE_ROW) {
        snprintf(recipient, sizeof recipient, "%s", td_column_text(statement, 0));
        reward = sqlite3_column_int(statement, 1);
    }
    sqlite3_finalize(statement);
    if (row != SQLITE_ROW) return td_fail(error, "Could not find the delivery reward.");
    return td_npc_coins(db, recipient, reward, "", error);
}

static bool assign_rival(sqlite3 *db, const char *id, int departure, bool *assigned, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO npc_journey(npc_id,origin,destination,departure,arrival,travelling,opening)"
        " SELECT j.rival,j.origin,j.destination,?2,?2+coalesce(timing.seconds,?3),1,'' FROM delivery_job j"
        " LEFT JOIN route_time timing ON timing.origin=j.origin AND timing.destination=j.destination"
        " JOIN npc_combatant r ON r.id=j.rival WHERE j.id=?1 AND j.status='open'"
        " AND NOT EXISTS (SELECT 1 FROM travel_party WHERE npc_id=r.id)"
        " AND r.hp>0 AND r.petrified=0 AND r.location_id=j.origin"
        " AND NOT EXISTS (SELECT 1 FROM npc_journey t WHERE t.npc_id=r.id)"
        " AND NOT EXISTS (SELECT 1 FROM encounter_fighter f WHERE f.npc_id=r.id AND f.active=1)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    sqlite3_bind_int(statement, 2, departure);
    sqlite3_bind_int(statement, 3, TD_TRAVEL_SECONDS);
    bool ok = td_step_done(db, statement, error);
    *assigned = ok && sqlite3_changes(db) == 1;
    sqlite3_finalize(statement);
    return ok && set_status(db, id, *assigned ? "rival" : "expired", error)
        && (*assigned || credit_reward(db, id, false, error));
}

bool td_jobs_tick(sqlite3 *db, int seconds, TdError *error)
{
    for (;;) {
        sqlite3_stmt *statement = NULL;
        const char *sql = "SELECT id,offer_until FROM delivery_job WHERE status='open' AND offer_until<=?1"
                          " ORDER BY offer_until,id LIMIT 1";
        if (!td_prepare(db, &statement, sql, error)) return false;
        sqlite3_bind_int(statement, 1, seconds);
        int status = sqlite3_step(statement);
        char id[TD_MAX_ACTOR_ID + 1];
        int departure = 0;
        if (status == SQLITE_ROW) {
            snprintf(id, sizeof id, "%s", td_column_text(statement, 0));
            departure = sqlite3_column_int(statement, 1);
        }
        sqlite3_finalize(statement);
        if (status == SQLITE_DONE) return true;
        if (status != SQLITE_ROW) return td_fail(error, "Could not read expiring jobs: %s", sqlite3_errmsg(db));
        bool assigned;
        if (!assign_rival(db, id, departure, &assigned, error)) return false;
    }
}

bool td_jobs_arrival(sqlite3 *db, const char *id, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT j.id,n.hp>0 AND n.location_id=j.destination FROM delivery_job j"
        " JOIN npc_combatant n ON n.id=j.rival WHERE j.status='rival' AND j.rival=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    int status = sqlite3_step(statement);
    char job[TD_MAX_ACTOR_ID + 1];
    bool delivered = false;
    if (status == SQLITE_ROW) {
        snprintf(job, sizeof job, "%s", td_column_text(statement, 0));
        delivered = sqlite3_column_int(statement, 1) != 0;
    }
    sqlite3_finalize(statement);
    if (status == SQLITE_DONE) return true;
    if (status != SQLITE_ROW) return td_fail(error, "Could not read the courier's job: %s", sqlite3_errmsg(db));
    return credit_reward(db, job, delivered, error)
        && set_status(db, job, delivered ? "rival-delivered" : "expired", error);
}

bool td_game_jobs(TdCampaign *campaign, TdJobVisitor visit, void *context, TdError *error)
{
    sqlite3 *db = campaign->db;
    if (!td_festival_list(db, visit, context, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT j.id,j.title,n.name,l.title,j.status,j.reward,j.offer_until FROM delivery_job j"
        " JOIN npc_combatant n ON n.id=j.issuer JOIN world_record l ON l.id=j.destination JOIN play_state p"
        " WHERE (j.origin=p.location_id AND j.offer_from<=p.seconds) OR j.status='player'"
        " ORDER BY j.offer_until,j.id";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        TdJobView job = {.id = td_column_text(statement, 0), .title = td_column_text(statement, 1),
                        .issuer = td_column_text(statement, 2), .destination = td_column_text(statement, 3),
                        .status = td_column_text(statement, 4), .reward_copper = sqlite3_column_int(statement, 5),
                        .offer_until = sqlite3_column_int(statement, 6)};
        visit(context, &job);
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Could not read delivery jobs: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static int action_index(const char *action)
{
    for (size_t i = 0; i < sizeof job_actions / sizeof job_actions[0]; ++i) {
        if (!strcmp(action, job_actions[i])) return (int)i;
    }
    return -1;
}

bool td_job_action(const char *action)
{
    return action_index(action) >= 0;
}

bool td_job_apply(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *id = dice->command->target;
    if (!td_valid_id(id)) return td_fail(error, "Give a delivery job ID.");
    bool festival_job = false;
    if (td_festival_job_id(id) && !td_festival_has_job(db, &festival_job, error)) return false;
    if (festival_job && strcmp(dice->command->action, "deliver")) return td_festival_action(db, state, dice, error);
    if (festival_job) return td_fail(error, "Use load-cart to work Len's shift.");
    int action = action_index(dice->command->action);
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT j.title,l.title,r.name,j.reward FROM delivery_job j"
        " JOIN world_record l ON l.id=j.destination JOIN npc_combatant r ON r.id=j.rival"
        " WHERE j.id=?1 AND (CASE WHEN ?3 THEN j.status='player' AND j.destination=?2"
        " ELSE j.status='open' AND j.origin=?2 AND ?4>=j.offer_from AND ?4<j.offer_until END)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, state->location_id);
    sqlite3_bind_int(statement, 3, action == JOB_DELIVER);
    sqlite3_bind_int(statement, 4, state->seconds);
    int row = sqlite3_step(statement);
    char title[TD_MAX_NAME + 1], destination[TD_MAX_NAME + 1], rival[TD_MAX_NAME + 1];
    int reward = 0;
    if (row == SQLITE_ROW) {
        snprintf(title, sizeof title, "%s", td_column_text(statement, 0));
        snprintf(destination, sizeof destination, "%s", td_column_text(statement, 1));
        snprintf(rival, sizeof rival, "%s", td_column_text(statement, 2));
        reward = sqlite3_column_int(statement, 3);
    }
    sqlite3_finalize(statement);
    if (row == SQLITE_DONE) return td_fail(error, "That job is unavailable here for this action.");
    if (row != SQLITE_ROW) return td_fail(error, "Could not read that delivery job: %s", sqlite3_errmsg(db));
    char *message = dice->result->message;
    size_t size = sizeof dice->result->message;
    char parcel[TD_MAX_ACTOR_ID + 10];
    snprintf(parcel, sizeof parcel, "Parcel (%s)", id);
    switch (action) {
        case JOB_TAKE:
            if (!td_add_inventory(db, parcel, error) || !set_status(db, id, "player", error)) return false;
            snprintf(message, size, "You take '%s'. Deliver the parcel to %s for %d cp.", title, destination, reward);
            return true;
        case JOB_DECLINE: {
            bool assigned;
            if (!assign_rival(db, id, state->seconds, &assigned, error)) return false;
            snprintf(message, size, assigned ? "You decline '%s'. %s takes the parcel and sets out."
                     : "You decline '%s'. %s is unavailable and the offer closes.", title, rival);
            return true;
        }
        case JOB_DELIVER:
            if (!td_player_coins(state, reward, "", error)
                || !td_inventory_take(db, parcel, 1, "You need the parcel to make the delivery.", error)
                || !set_status(db, id, "delivered", error)) return false;
            snprintf(message, size, "You deliver '%s' in %s and receive %d cp.", title, destination, reward);
            return true;
        default: return td_fail(error, "Unknown job action.");
    }
}
