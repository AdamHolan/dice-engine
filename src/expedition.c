#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

/* The workshop supplies times and probabilities. Each pool ID represents
   one distinct group available for a first meeting, shared across visits. */
bool td_expedition_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS route_time(origin TEXT NOT NULL REFERENCES world_record(id),"
        " destination TEXT NOT NULL REFERENCES world_record(id),seconds INTEGER NOT NULL CHECK(seconds BETWEEN 1 AND 86400),"
        " PRIMARY KEY(origin,destination));"
        "CREATE TABLE IF NOT EXISTS expedition(id INTEGER PRIMARY KEY CHECK(id=1),"
        " base TEXT NOT NULL REFERENCES world_record(id),turn INTEGER NOT NULL CHECK(turn BETWEEN 60 AND 86400),"
        " cadence INTEGER NOT NULL CHECK(cadence BETWEEN 1 AND 100),die INTEGER NOT NULL CHECK(die BETWEEN 2 AND 20),"
        " visit INTEGER NOT NULL DEFAULT 1,elapsed INTEGER NOT NULL DEFAULT 0);"
        "CREATE TABLE IF NOT EXISTS expedition_area(location TEXT PRIMARY KEY NOT NULL REFERENCES world_record(id),"
        " on_entry INTEGER NOT NULL CHECK(on_entry IN (0,1)),visited INTEGER NOT NULL DEFAULT 0);"
        "CREATE TABLE IF NOT EXISTS expedition_pool(ordinal INTEGER PRIMARY KEY,token TEXT UNIQUE NOT NULL);"
        "CREATE TABLE IF NOT EXISTS expedition_check(seq INTEGER PRIMARY KEY,command TEXT NOT NULL,visit INTEGER NOT NULL,"
        " seconds INTEGER NOT NULL,location TEXT NOT NULL REFERENCES world_record(id),reason TEXT NOT NULL,"
        " face INTEGER NOT NULL,draw TEXT UNIQUE REFERENCES expedition_pool(token));"
        "CREATE INDEX IF NOT EXISTS expedition_command ON expedition_check(command);"
        "CREATE TABLE IF NOT EXISTS expedition_member(npc_id TEXT PRIMARY KEY NOT NULL,"
        " token TEXT NOT NULL REFERENCES expedition_pool(token),name TEXT NOT NULL,profile TEXT NOT NULL);"
        "CREATE INDEX IF NOT EXISTS expedition_group ON expedition_member(token);"
        "CREATE TABLE IF NOT EXISTS expedition_leg(id INTEGER PRIMARY KEY CHECK(id=1),"
        " origin TEXT NOT NULL REFERENCES world_record(id),destination TEXT NOT NULL REFERENCES world_record(id),"
        " remaining INTEGER NOT NULL CHECK(remaining>0));", error)
        && td_residents_schema(db,error);
}

static bool valid_policy(sqlite3 *db, bool *enabled, bool *timed_only, TdError *error)
{
    sqlite3_stmt *q = NULL;
    const char *sql =
        "WITH config AS (SELECT document->'$.treedaleExpedition' e,document FROM workshop WHERE id=1)"
        " SELECT e IS NOT NULL,json_type(document,'$.treedaleStart')='object' AND json_type(e)='object'"
        " AND (SELECT count(*) FROM json_each(document) WHERE key='treedaleExpedition')=1"
        " AND instr(e,'\\u0000')=0 AND json_type(e,'$.routes')='array'"
        " AND (((SELECT count(*) FROM json_each(e))=1 AND json_array_length(e,'$.routes')>0)"
        " OR ((SELECT count(*) FROM json_each(e))=6+(json_type(e,'$.members') IS NOT NULL)"
        " +(json_type(e,'$.base') IS NOT NULL)"
        " AND coalesce(json_type(e,'$.base')='text',1)"
        " AND coalesce(json_type(e,'$.members')='array',1)"
        " AND json_type(e,'$.turnSeconds')='integer' AND json_type(e,'$.checkEvery')='integer'"
        " AND json_type(e,'$.die')='integer'"
        " AND json_type(e,'$.areas')='object'"
        " AND ((json_type(e,'$.pool')='array' AND json_array_length(e,'$.pool') BETWEEN 1 AND 10000"
        " AND json_type(e,'$.populations') IS NULL)"
        " OR (json_type(e,'$.populations')='array' AND json_array_length(e,'$.populations') BETWEEN 1 AND 20"
        " AND json_type(e,'$.pool') IS NULL AND json_type(e,'$.members') IS NULL))"
        " AND EXISTS(SELECT 1 FROM json_each(e,'$.areas'))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(e,'$.areas') WHERE type NOT IN ('true','false'))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(e,'$.pool') WHERE type<>'text')))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(e,'$.routes') WHERE type<>'array'"
        " OR json_array_length(value)<>3 OR json_type(value,'$[0]') IS NOT 'text'"
        " OR json_type(value,'$[1]') IS NOT 'text' OR json_type(value,'$[2]') IS NOT 'integer'),json_type(e,'$.areas') IS NULL FROM config";
    if (!td_prepare(db,&q,sql,error)) return false;
    bool ok = sqlite3_step(q)==SQLITE_ROW;
    *timed_only = ok && sqlite3_column_int(q,2);
    *enabled = ok && sqlite3_column_int(q,0);
    ok = ok && (!*enabled || sqlite3_column_int(q,1));
    sqlite3_finalize(q);
    return ok || td_fail(error,"Invalid treedaleExpedition fields.");
}

/* Roster IDs are reserved at import. They become live NPCs only on a draw. */
static bool import_members(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,
        "SELECT m.value->>'$.id',m.value->>'$.name',m.value->>'$.profile',m.value->>'$.group',"
        " m.type='object' AND (SELECT count(*) FROM json_each(m.value))=4"
        " AND json_type(m.value,'$.id')='text' AND json_type(m.value,'$.name')='text'"
        " AND json_type(m.value,'$.group')='text' AND json_type(m.value,'$.profile')='text'"
        " FROM workshop,json_each(document,'$.treedaleExpedition.members') m",error)) return false;
    int rc;
    bool ok = true;
    while (ok && (rc=sqlite3_step(q))==SQLITE_ROW) {
        TdNpc npc;
        const char *id = td_column_text(q,0), *name = td_column_text(q,1), *profile = td_column_text(q,2);
        sqlite3_stmt *row = NULL;
        ok = sqlite3_column_int(q,4) && strcmp(id,TD_SPIRIT_ID)
            && td_npc_profile(&npc,id,name,profile,-1,-1,-1,error)
            && td_prepare(db,&row,"INSERT INTO expedition_member(npc_id,name,profile,token)"
                             " VALUES(?1,?2,?3,?4)",error);
        if (ok) {
            for (int i=0; i<4; ++i) td_bind_text(row,i+1,td_column_text(q,i));
            ok = td_step_done(db,row,error);
        }
        sqlite3_finalize(row);
    }
    sqlite3_finalize(q);
    return (ok && rc==SQLITE_DONE) || td_fail(error,"Invalid expedition member or group.");
}

static bool place_group(sqlite3 *db, const char *group, const char *location, int at, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,"SELECT npc_id,name,profile FROM expedition_member WHERE token=?1",error)) return false;
    td_bind_text(q,1,group);
    int rc;
    bool ok = true;
    while (ok && (rc=sqlite3_step(q))==SQLITE_ROW) {
        TdNpc npc;
        ok = td_npc_profile(&npc,td_column_text(q,0),td_column_text(q,1),td_column_text(q,2),-1,-1,-1,error);
        if (ok) ok = td_place_profile(db,&npc,location,at,error);
    }
    sqlite3_finalize(q);
    return ok && (rc==SQLITE_DONE || td_fail(error,"Cannot place expedition group."));
}

bool td_expedition_import(sqlite3 *db, TdError *error)
{
    bool enabled, timed_only;
    if (!valid_policy(db,&enabled,&timed_only,error)) return false;
    if (!enabled) return true;
    if (!timed_only && (!td_execute(db,
        "INSERT INTO expedition(id,base,turn,cadence,die)"
        " SELECT 1,w.id,e->>'$.turnSeconds',e->>'$.checkEvery',e->>'$.die'"
        " FROM (SELECT document->'$.treedaleExpedition' e,document FROM workshop) JOIN world_record w"
        " ON w.kind='location' AND w.title=coalesce(e->>'$.base',document->>'$.treedaleStart.location') COLLATE NOCASE",error)
        || sqlite3_changes(db)!=1)) return false;
    sqlite3_stmt *q = NULL;
    const char *sql =
        "WITH spec AS (SELECT document->'$.treedaleExpedition' e FROM workshop)"
        " SELECT 0,key,NULL,value FROM spec,json_each(e,'$.areas')"
        " UNION ALL SELECT 1,value->>0,value->>1,value->>2 FROM spec,json_each(e,'$.routes')"
        " UNION ALL SELECT 2,value,NULL,key FROM spec,json_each(e,'$.pool')";
    if (!td_prepare(db,&q,sql,error)) return false;
    const char *insert[] = {
        "INSERT INTO expedition_area(location,on_entry) SELECT ?1,?3 FROM expedition WHERE base<>?1"
        " AND NOT EXISTS(SELECT 1 FROM world_record w JOIN workshop s ON w.title=s.document->>'$.treedaleStart.location'"
        " COLLATE NOCASE WHERE w.id=?1)",
        "INSERT INTO route_time VALUES(?1,?2,?3)",
        "INSERT INTO expedition_pool VALUES(?3,?1)"
    };
    int rc;
    bool ok = true;
    while (ok && (rc=sqlite3_step(q))==SQLITE_ROW) {
        int kind = sqlite3_column_int(q,0);
        const char *name = td_column_text(q,1);
        char from[TD_LOCATION_ID_SIZE], to[TD_LOCATION_ID_SIZE], actual[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME+1];
        if (kind==2) ok = td_valid_id(name);
        else ok = strlen(name)<=TD_MAX_NAME && td_find_location(db,name,from,error);
        if (ok && kind==1) {
            const char *dest = td_column_text(q,2);
            ok = td_find_location(db,dest,to,error) && td_route(db,from,dest,actual,title,error)
                && !strcmp(to,actual) && strcmp(from,to);
        }
        sqlite3_stmt *row = NULL;
        if (ok) ok = td_prepare(db,&row,insert[kind],error);
        if (ok) {
            td_bind_text(row,1,kind==2 ? name : from);
            if (kind==1) td_bind_text(row,2,to);
            sqlite3_bind_int64(row,3,sqlite3_column_int64(q,3));
            ok = td_step_done(db,row,error) && sqlite3_changes(db)==1;
        }
        sqlite3_finalize(row);
    }
    sqlite3_finalize(q);
    if (!ok || rc!=SQLITE_DONE) return td_fail(error,"Invalid expedition area, directed route or group ID.");
    return timed_only || (import_members(db,error) && td_residents_import(db,error));
}

/* Unattended travel and combat escape cannot bypass a pressure crossing. */
bool td_route_seconds(sqlite3 *db, const char *from, const char *to, int *seconds, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,"SELECT 1 FROM pressure_plate WHERE a=min(?1,?2) AND b=max(?1,?2)",error)) return false;
    td_bind_text(q,1,from);
    td_bind_text(q,2,to);
    int rc=sqlite3_step(q);
    sqlite3_finalize(q);
    if (rc!=SQLITE_DONE) return td_fail(error,"This route requires a party crossing.");
    return td_walk_seconds(db,from,to,seconds,error);
}

bool td_walk_seconds(sqlite3 *db, const char *from, const char *to, int *seconds, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,"SELECT seconds FROM route_time WHERE origin=?1 AND destination=?2"
                       " UNION ALL SELECT 0 FROM water_channel WHERE origin=?1 AND destination=?2",error)) return false;
    td_bind_text(q,1,from);
    td_bind_text(q,2,to);
    int rc = sqlite3_step(q);
    *seconds = rc==SQLITE_ROW ? sqlite3_column_int(q,0) : TD_TRAVEL_SECONDS;
    sqlite3_finalize(q);
    if (!*seconds) return td_fail(error,"Water crossing requires an explicit method.");
    return rc==SQLITE_ROW || rc==SQLITE_DONE || td_fail(error,"Cannot read route duration.");
}

bool td_resupply(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    if (*dice->command->target) return td_fail(error,"Resupply takes no target.");
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,"UPDATE expedition SET visit=visit+1,elapsed=0 WHERE base=?1"
                    " AND EXISTS(SELECT 1 FROM expedition_area WHERE visited=visit)",error)) return false;
    td_bind_text(q,1,state->location_id);
    bool ok = td_step_done(db,q,error);
    sqlite3_finalize(q);
    if (!ok || !sqlite3_changes(db)) return td_fail(error,"Return to base after exploring before resupplying.");
    strcpy(dice->result->message,"Ready for another expedition.");
    return true;
}

/* Private dice consume the same manual input stream, but never enter the
   public action's dice string. Draw IDs are durable even after resupply. */
static bool check(sqlite3 *db, TdPlayDice *dice, int sides, int at, const char *location,
                  const char *reason, bool *drawn, TdError *error)
{
    const TdGameCommand *cmd = dice->command;
    int face;
    if (!td_expedition_roll(dice,sides,&face,error)) return false;
    sqlite3_stmt *q = NULL;
    const char *sql =
        "INSERT INTO expedition_check(command,visit,seconds,location,reason,face,draw)"
        " SELECT ?1,visit,?2,?3,?4,?5,CASE WHEN ?5=1 THEN"
        " (SELECT token FROM expedition_pool WHERE NOT EXISTS"
        " (SELECT 1 FROM expedition_check WHERE draw=token) ORDER BY ordinal LIMIT 1) END"
        " FROM expedition RETURNING draw,seq,(SELECT count(*) FROM expedition_population)";
    if (!td_prepare(db,&q,sql,error)) return false;
    td_bind_text(q,1,cmd->id);
    sqlite3_bind_int(q,2,at);
    td_bind_text(q,3,location);
    td_bind_text(q,4,reason);
    sqlite3_bind_int(q,5,face);
    bool ok = sqlite3_step(q)==SQLITE_ROW;
    sqlite3_int64 seq=ok ? sqlite3_column_int64(q,1) : 0;
    int groups=ok ? sqlite3_column_int(q,2) : 0;
    *drawn = ok && sqlite3_column_type(q,0)!=SQLITE_NULL;
    char group[TD_MAX_ACTOR_ID+1];
    if (*drawn) strcpy(group,td_column_text(q,0));
    ok = ok && td_step_done(db,q,error);
    sqlite3_finalize(q);
    if (!ok) return td_fail(error,"Cannot record expedition check.");
    if (face==1 && groups) return td_residents_draw(db,dice,seq,location,groups,drawn,error);
    return !*drawn || place_group(db,group,location,at,error);
}

static bool pause_route(sqlite3 *db, const TdPlayState *before, TdPlayState *after, int at, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,"INSERT OR REPLACE INTO expedition_leg VALUES(1,?1,?2,?3)",error)) return false;
    td_bind_text(q,1,before->location_id);
    td_bind_text(q,2,after->location_id);
    sqlite3_bind_int(q,3,after->seconds-at);
    bool ok = td_step_done(db,q,error);
    sqlite3_finalize(q);
    strcpy(after->location_id,before->location_id);
    strcpy(after->place,before->place);
    return ok;
}

bool td_expedition_tick(sqlite3 *db, const TdPlayState *before, TdPlayState *after,
                        TdPlayDice *dice, TdError *error)
{
    bool moved = strcmp(before->location_id,after->location_id)!=0;
    if (!before->independent || (!moved && before->seconds==after->seconds)) return true;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,
        "SELECT elapsed,turn*cadence,die,EXISTS(SELECT 1 FROM expedition_area WHERE location=?1) FROM expedition",error))
        return false;
    td_bind_text(q,1,before->location_id);
    int rc = sqlite3_step(q);
    if (rc!=SQLITE_ROW) {
        sqlite3_finalize(q);
        if (rc!=SQLITE_DONE) return td_fail(error,"Cannot load expedition.");
        return td_pressure_arrive(db,before,after,dice,error);
    }
    int elapsed = sqlite3_column_int(q,0), period = sqlite3_column_int(q,1), die = sqlite3_column_int(q,2);
    bool active = sqlite3_column_int(q,3), drawn;
    sqlite3_finalize(q);
    if (active) {
        bool searching = !strcmp(dice->command->action,"investigate");
        bool waiting = !strcmp(dice->command->action,"wait") || !strcmp(dice->command->action,"wait-until");
        for (int offset=period-elapsed%period; offset<=after->seconds-before->seconds; offset+=period) {
            int at = before->seconds+offset;
            if (!check(db,dice,die,at,before->location_id,"periodic",&drawn,error)) return false;
            if (!drawn) continue;
            /* Exact ties finish the action. A mid-route encounter stays on
               the origin side of the edge until the party completes it. */
            if (at < after->seconds) {
                if (dice->method[0] || !strcmp(dice->command->action,"move")) {
                    if (!pause_route(db,before,after,at,error)) return false;
                    moved = false;
                    strcpy(dice->result->message,"Travel interrupted before arrival.");
                } else if (dice->ascent_from[0]) {
                    *after = *before;
                    moved = false;
                    strcpy(dice->result->message,"Ascent interrupted before reaching the lip.");
                } else if (td_rest_action(dice->command->action)) {
                    strcpy(dice->result->message,"Rest interrupted before recovery.");
                } else if (searching) {
                    strcpy(dice->result->message,"Investigation interrupted before completion.");
                } else if (waiting) {
                    snprintf(dice->result->message,sizeof dice->result->message,"You wait %d seconds.",offset);
                } else continue;
                dice->interrupted = true;
                after->seconds = at;
                break;
            }
        }
        if (!td_prepare(db,&q,"UPDATE expedition SET elapsed=elapsed+?1",error)) return false;
        sqlite3_bind_int(q,1,after->seconds-before->seconds);
        bool ok = td_step_done(db,q,error);
        sqlite3_finalize(q);
        if (!ok) return false;
    }
    if (!moved) return true;
    if (!before->pocket.until && !after->pocket.until && !td_execute(db,"DELETE FROM expedition_leg",error))
        return false;
    if (!td_pressure_arrive(db,before,after,dice,error)) return false;
    /* Resolve entry only for the final player location, including a fall. */
    if (!td_prepare(db,&q,"SELECT EXISTS(SELECT 1 FROM expedition_area,expedition"
                          " WHERE location=?1 AND on_entry AND visited<>visit)",error)) return false;
    td_bind_text(q,1,after->location_id);
    rc=sqlite3_step(q);
    bool entry=rc==SQLITE_ROW && sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    if (rc!=SQLITE_ROW) return td_fail(error,"Cannot check arrival.");
    if (entry && !check(db,dice,die,after->seconds,after->location_id,"entry",&drawn,error)) return false;
    if (!td_prepare(db,&q,"UPDATE expedition_area SET visited=(SELECT visit FROM expedition) WHERE location=?1",error))
        return false;
    td_bind_text(q,1,after->location_id);
    bool ok = td_step_done(db,q,error);
    sqlite3_finalize(q);
    return ok;
}

bool td_expedition_read(const char *save, const char *id, void (*receive)(const char *), TdError *error)
{
    if (!save || !receive || (id && !td_valid_id(id))) return td_fail(error,"Invalid expedition request.");
    TdCampaign campaign = {0};
    sqlite3_stmt *q = NULL;
    const char *sql =
        "WITH action AS (SELECT id FROM game_event WHERE ?1 IS NULL OR id=?1 ORDER BY sequence DESC LIMIT 1)"
        " SELECT json_object('visit',visit,'turns',elapsed/turn,'partialSeconds',elapsed%turn,"
        " 'base',(SELECT title FROM world_record WHERE id=expedition.base),"
        " 'nextIn',turn*cadence-elapsed%(turn*cadence),'command',action.id,"
        " 'leg',json((SELECT json_object('to',w.title,'remaining',l.remaining) FROM expedition_leg l"
        " JOIN world_record w ON w.id=l.destination)),"
        " 'local',json((SELECT json_group_array(json_object('group',token,'id',npc_id,'name',name,'hp',hp))"
        " FROM (SELECT m.token,m.npc_id,n.name,n.hp FROM (SELECT token,npc_id FROM expedition_member"
        " UNION ALL SELECT token,npc_id FROM expedition_resident) m"
        " JOIN npc_combatant n ON n.id=m.npc_id JOIN play_state p ON p.location_id=n.location_id"
        " WHERE NOT EXISTS(SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id AND j.travelling)"
        " ORDER BY m.token,m.npc_id))),"
        " 'lastDraw',(SELECT command FROM expedition_check LEFT JOIN expedition_selection USING(seq)"
        " WHERE draw IS NOT NULL OR json_array_length(selected)>0 ORDER BY seq DESC LIMIT 1),"
        " 'remaining',CASE WHEN NOT EXISTS(SELECT 1 FROM expedition_population) THEN"
        " (SELECT count(*) FROM expedition_pool)-(SELECT count(draw) FROM expedition_check) END,"
        " 'populations',json((SELECT json_group_array(json_object('id',g.token,'home',w.title,"
        " 'available',(SELECT count(*) " TD_AVAILABLE_RESIDENTS " AND r.token=g.token)))"
        " FROM expedition_population g JOIN world_record w ON w.id=g.home)),"
        " 'checked',json((SELECT json_group_array(title) FROM expedition_area a JOIN world_record w"
        " ON w.id=a.location WHERE a.on_entry AND a.visited=visit)),"
        " 'checks',json((SELECT json_group_array(json_patch(json_object('at',seconds,'place',title,"
        " 'reason',reason,'face',face,'group',coalesce(draw,CASE WHEN json_array_length(selected)>0 THEN token END)),"
        " CASE WHEN token IS NULL THEN '{}' ELSE json_object('population',token,'requested',requested,"
        " 'rolls',json(rolls),'selected',json(selected)) END)) FROM"
        " (SELECT c.*,w.title,s.token,s.requested,s.rolls,s.selected FROM expedition_check c"
        " JOIN world_record w ON w.id=c.location LEFT JOIN expedition_selection s ON s.seq=c.seq"
        " WHERE c.command=action.id ORDER BY c.seq)))) FROM expedition,action";
    bool ok = td_dm_begin(&campaign,save,false) && td_prepare(campaign.db,&q,sql,error);
    if (ok) {
        if (id) td_bind_text(q,1,id);
        ok = sqlite3_step(q)==SQLITE_ROW && sqlite3_column_text(q,0);
        if (ok) receive(td_column_text(q,0));
    }
    sqlite3_finalize(q);
    sqlite3_close(campaign.db);
    return ok || td_fail(error,"No expedition or matching command in this save.");
}
