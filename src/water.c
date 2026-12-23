#include "game_internal.h"

#include <stdio.h>
#include <string.h>

bool td_water_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS water_channel("
        " origin TEXT NOT NULL REFERENCES world_record(id), destination TEXT NOT NULL REFERENCES world_record(id),"
        " rowing INTEGER NOT NULL CHECK(rowing BETWEEN 1 AND 86400),"
        " swimming INTEGER NOT NULL CHECK(swimming BETWEEN 1 AND 86400),"
        " PRIMARY KEY(origin,destination), CHECK(origin<>destination));"
        "CREATE TABLE IF NOT EXISTS water_craft(id TEXT PRIMARY KEY NOT NULL,"
        " location TEXT NOT NULL REFERENCES world_record(id), seats INTEGER NOT NULL CHECK(seats BETWEEN 1 AND 100),"
        " cargo INTEGER NOT NULL CHECK(cargo BETWEEN 0 AND 100000));"
        "CREATE TABLE IF NOT EXISTS water_progress("
        " leg INTEGER PRIMARY KEY REFERENCES expedition_leg(id) ON DELETE CASCADE, method TEXT NOT NULL, roster TEXT NOT NULL)",error);
}

/* A channel replaces both ordinary walking directions. Validate both workshop
 * edges and reject overlapping time overrides before publishing the save. */
bool td_water_import(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,
        "WITH config AS (SELECT document, document->'$.treedaleWater' w FROM workshop)"
        " SELECT w IS NULL OR (json_type(document,'$.treedaleStart')='object'"
        " AND (SELECT count(*) FROM json_each(document) WHERE key='treedaleWater')=1"
        " AND json_type(w)='object' AND instr(w,'\\u0000')=0 AND (SELECT count(*) FROM json_each(w))=2"
        " AND json_type(w,'$.channels')='array' AND json_array_length(w,'$.channels')>0"
        " AND json_type(w,'$.craft')='array') FROM config",error)) return false;
    bool ok = sqlite3_step(q)==SQLITE_ROW && sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    if (!ok) return td_fail(error,"Invalid treedaleWater fields.");
    if (!td_prepare(db,&q,
        "WITH rows AS (SELECT 0 boat,value v,type kind FROM workshop,json_each(document,'$.treedaleWater.channels')"
        " UNION ALL SELECT 1,value,type FROM workshop,json_each(document,'$.treedaleWater.craft'))"
        " SELECT boat,v->>0,v->>1,v->>2,v->>3,kind='array' AND json_array_length(v)=4"
        " AND json_type(v,'$[0]')='text' AND json_type(v,'$[1]')='text'"
        " AND json_type(v,'$[2]')='integer' AND json_type(v,'$[3]')='integer' FROM rows ORDER BY boat",error))
        return false;
    int rc;
    while ((rc=sqlite3_step(q))==SQLITE_ROW) {
        bool boat = sqlite3_column_int(q,0);
        const char *a=td_column_text(q,1), *b=td_column_text(q,2);
        char from[TD_LOCATION_ID_SIZE], to[TD_LOCATION_ID_SIZE], back[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME+1];
        if (!sqlite3_column_int(q,5) || !*a || !*b || !td_find_location(db,b,to,error)) break;
        if (boat) {
            if (!td_valid_id(a) || !strcmp(a,"swim")) break;
        } else if (!td_find_location(db,a,from,error)
                   || !td_route(db,from,b,back,title,error) || strcmp(back,to)
                   || !td_route(db,to,a,back,title,error) || strcmp(back,from)) break;
        sqlite3_stmt *row = NULL;
        const char *sql = boat ?
            "INSERT INTO water_craft SELECT ?1,?2,?3,?4 WHERE EXISTS(SELECT 1 FROM water_channel WHERE origin=?2)" :
            "INSERT INTO water_channel SELECT ?1,?2,?3,?4 WHERE NOT EXISTS"
            " (SELECT 1 FROM route_time WHERE origin=?1 AND destination=?2)";
        if (!td_prepare(db,&row,sql,error)) break;
        for (int reverse=0; reverse<(boat?1:2); ++reverse) {
            sqlite3_reset(row);
            td_bind_text(row,1,boat?a:reverse?to:from);
            td_bind_text(row,2,reverse?from:to);
            sqlite3_bind_int64(row,3,sqlite3_column_int64(q,3));
            sqlite3_bind_int64(row,4,sqlite3_column_int64(q,4));
            ok = td_step_done(db,row,error) && sqlite3_changes(db)==1;
            if (!ok) break;
        }
        sqlite3_finalize(row);
        if (!ok) break;
    }
    sqlite3_finalize(q);
    return rc==SQLITE_DONE || td_fail(error,"Invalid water channel, craft or duplicate route.");
}

bool td_cross(TdCampaign *campaign, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    sqlite3 *db = campaign->db;
    const char *target=dice->command->target, *space=strchr(target,' ');
    if (!space || !space[1] || space-target>TD_MAX_ACTOR_ID)
        return td_fail(error,"Use cross 'swim DESTINATION' or 'CRAFT DESTINATION'.");
    memcpy(dice->method,target,(size_t)(space-target));
    dice->method[space-target]=0;
    bool swim = !strcmp(dice->method,"swim");
    char to[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME+1];
    if (!td_route(db,state->location_id,space+1,to,title,error)
        || !td_scene_depart(db,state->location_id,to,error)) return false;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,
        "SELECT coalesce(l.remaining,iif(?3='swim',c.swimming,c.rowing)),b.seats,b.cargo,"
        " 1+(SELECT count(*) FROM travel_party WHERE following)"
        " FROM water_channel c LEFT JOIN water_craft b ON b.id=?3 AND b.location=c.origin"
        " LEFT JOIN (expedition_leg l JOIN water_progress p ON p.leg=l.id)"
        " ON l.origin=c.origin AND l.destination=c.destination AND p.method=?3 AND p.roster=" TD_WATER_ROSTER
        " WHERE c.origin=?1 AND c.destination=?2 AND (?3='swim' OR b.id IS NOT NULL)",error)) return false;
    td_bind_text(q,1,state->location_id);
    td_bind_text(q,2,to);
    td_bind_text(q,3,dice->method);
    if (sqlite3_step(q)!=SQLITE_ROW) {
        sqlite3_finalize(q);
        return td_fail(error,"No such crossing or craft here.");
    }
    int duration=sqlite3_column_int(q,0), seats=sqlite3_column_int(q,1), cargo=sqlite3_column_int(q,2);
    dice->travelers=sqlite3_column_int(q,3);
    sqlite3_finalize(q);
    if (!swim && seats<dice->travelers) return td_fail(error,"Too few seats for the traveling party.");
    TdLoadView load;
    if (!td_load_read(campaign,state,&load,NULL,NULL,NULL,error)) return false;
    if (load.unweighed_stacks) return td_fail(error,"Resolve unknown cargo weights before crossing.");
    if (swim ? load.over_capacity : load.carried_lb>cargo)
        return td_fail(error,"Load exceeds crossing capacity.");
    if (state->seconds>INT32_MAX-duration) return td_fail(error,"Crossing exceeds campaign clock.");
    strcpy(state->location_id,to);
    strcpy(state->place,title);
    state->seconds+=duration;
    snprintf(dice->result->message,sizeof dice->result->message,"You %s to %s.",swim?"swim":"row",title);
    return true;
}

/* Only arrival relocates the craft. A paused leg belongs to its original method. */
bool td_cross_finish(sqlite3 *db, const TdPlayState *before, const TdPlayState *after,
                     const TdPlayDice *dice, TdError *error)
{
    if (!dice->interrupted && !strcmp(dice->method,"swim")) return true;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,dice->interrupted ?
        "INSERT INTO water_progress VALUES(1,?1," TD_WATER_ROSTER ")" :
        "UPDATE water_craft SET location=?2 WHERE id=?1 AND location=?3",error)) return false;
    td_bind_text(q,1,dice->method);
    if (!dice->interrupted) {
        td_bind_text(q,2,after->location_id);
        td_bind_text(q,3,before->location_id);
    }
    bool ok=td_step_done(db,q,error) && sqlite3_changes(db)==1;
    sqlite3_finalize(q);
    return ok || td_fail(error,"Unable to commit crossing.");
}
