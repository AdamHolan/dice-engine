#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

bool td_service_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS service_offer("
        " id TEXT PRIMARY KEY NOT NULL, location TEXT NOT NULL, area TEXT NOT NULL, name TEXT NOT NULL,"
        " price INTEGER NOT NULL CHECK(price BETWEEN 1 AND 1000000),"
        " duration INTEGER CHECK(duration BETWEEN 1 AND 31536000), checkout INTEGER CHECK(checkout BETWEEN 0 AND 23),"
        " capacity INTEGER CHECK(capacity BETWEEN 1 AND 1000000), CHECK((duration IS NULL)<>(checkout IS NULL)),"
        " FOREIGN KEY(location,area) REFERENCES scene_area(location,id));"
        "CREATE TABLE IF NOT EXISTS service_sale("
        " event TEXT PRIMARY KEY NOT NULL REFERENCES game_event(id) DEFERRABLE INITIALLY DEFERRED,"
        " offer TEXT NOT NULL REFERENCES service_offer(id), payer TEXT NOT NULL REFERENCES actor(id),"
        " npc TEXT REFERENCES npc_combatant(id), issued INTEGER NOT NULL, expires INTEGER NOT NULL CHECK(expires>issued),"
        " paid INTEGER NOT NULL CHECK(paid>0));"
        "CREATE INDEX IF NOT EXISTS service_expiry ON service_sale(offer,expires)", error);
}

bool td_services_prepare(sqlite3 *db, const char *location, const char *doc, TdError *error)
{
    sqlite3_stmt *q = NULL;
    const char *sql =
        "SELECT value->>'$.id',type='object' AND json_type(value,'$.id')='text'"
        " AND instr(value->>'$.id',char(0))=0 AND json_type(value,'$.area')='text'"
        " AND json_type(value,'$.name')='text' AND instr(value->>'$.name',char(0))=0"
        " AND length(CAST(trim(value->>'$.name') AS BLOB))>0 AND length(CAST(value->>'$.name' AS BLOB))<=127"
        " AND json_type(value,'$.priceCp')='integer'"
        " AND coalesce(json_type(value,'$.validSeconds'),'integer')='integer'"
        " AND coalesce(json_type(value,'$.untilHour'),'integer')='integer'"
        " AND coalesce(json_type(value,'$.capacity'),'integer')='integer'"
        " FROM json_each(?1,'$.layout.services')";
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, doc);
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        if (!sqlite3_column_int(q, 1) || !td_valid_id(td_column_text(q, 0))) break;
    }
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE) return td_fail(error, "Invalid scene service definition.");
    if (!td_prepare(db, &q,
        "INSERT INTO service_offer(id,location,area,name,price,duration,checkout,capacity)"
        " SELECT value->>'$.id',?2,value->>'$.area',value->>'$.name',value->>'$.priceCp',"
        " value->>'$.validSeconds',value->>'$.untilHour',value->>'$.capacity' FROM json_each(?1,'$.layout.services')",
        error)) return false;
    td_bind_text(q, 1, doc);
    td_bind_text(q, 2, location);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    return ok;
}

/* A null npc denotes the payer. The play transaction serializes capacity checks,
 * debit, sale and event. A still-valid grant can be presented under a new key. */
bool td_service(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *target = dice->command->target;
    const char *npc = strstr(target, " npc:");
    char id[TD_MAX_ACTOR_ID + 1];
    size_t len = npc ? (size_t)(npc - target) : strlen(target);
    if (len >= sizeof id) return td_fail(error, "Invalid service ID.");
    memcpy(id, target, len);
    id[len] = 0;
    if (!td_valid_id(id)) return td_fail(error, "Use service ID [npc:COMPANION].");
    if (npc) {
        npc += 5;
        bool together = false;
        if (!td_valid_id(npc)) return td_fail(error, "Invalid companion ID.");
        if (!td_scout_together(db, npc, &together, error)) return false;
        if (!together) return td_fail(error, "Companion must be present.");
    }
    sqlite3_stmt *q = NULL;
    const char *sql =
        "WITH active AS (SELECT * FROM service_sale WHERE offer=?1 AND issued<=?3 AND expires>?3)"
        " SELECT o.price,coalesce(o.duration,86400-((?3+86400-o.checkout*3600)%86400)),"
        " o.capacity IS NULL OR o.capacity>(SELECT count(*) FROM active),g.issued,g.expires,"
        " json_quote(coalesce(n.name,a.name))"
        " FROM service_offer o JOIN scene_map m ON m.location=o.location AND m.current_area=o.area"
        " JOIN actor a ON a.id=?4 LEFT JOIN active g ON g.payer=?4 AND g.npc IS ?5"
        " LEFT JOIN npc_combatant n ON n.id=?5 AND n.location_id=?2 AND n.hp>0"
        " WHERE o.id=?1 AND o.location=?2 AND (?5 IS NULL OR EXISTS"
        " (SELECT 1 FROM travel_party WHERE npc_id=n.id AND following))";
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, id);
    td_bind_text(q, 2, state->location_id);
    sqlite3_bind_int(q, 3, state->seconds);
    td_bind_text(q, 4, state->actor.id);
    td_bind_text(q, 5, npc);
    if (sqlite3_step(q) != SQLITE_ROW) {
        sqlite3_finalize(q);
        return td_fail(error, "Service unavailable here for that holder.");
    }
    bool existing = sqlite3_column_type(q, 3) != SQLITE_NULL;
    bool available = sqlite3_column_int(q, 2);
    int price = existing ? 0 : sqlite3_column_int(q, 0);
    int issued = existing ? sqlite3_column_int(q, 3) : state->seconds;
    sqlite3_int64 expires = existing ? sqlite3_column_int64(q, 4) : issued + sqlite3_column_int64(q, 1);
    int size = snprintf(dice->service, sizeof dice->service,
        "{\"id\":\"%s\",\"holder\":%s,\"issued\":%d,\"expires\":%lld,\"chargedCp\":%d}",
        id, td_column_text(q, 5), issued, (long long)expires, price);
    sqlite3_finalize(q);
    if (size < 0 || (size_t)size >= sizeof dice->service || expires > INT_MAX)
        return td_fail(error, "Service exceeds campaign limits.");
    if (existing) {
        strcpy(dice->result->message, "Existing proof is valid.");
        return true;
    }
    if (!available) return td_fail(error, "Service at capacity.");
    if (!td_player_coins(state, -price, "Insufficient funds for service.", error)) return false;
    if (!td_prepare(db, &q,
        "INSERT INTO service_sale(event,offer,payer,npc,issued,expires,paid) VALUES(?1,?2,?3,?4,?5,?6,?7)",
        error)) return false;
    td_bind_text(q, 1, dice->command->id);
    td_bind_text(q, 2, id);
    td_bind_text(q, 3, state->actor.id);
    td_bind_text(q, 4, npc);
    sqlite3_bind_int(q, 5, issued);
    sqlite3_bind_int64(q, 6, expires);
    sqlite3_bind_int(q, 7, price);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    if (ok) strcpy(dice->result->message, "Service purchased.");
    return ok;
}
