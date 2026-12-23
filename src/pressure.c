#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

/* A physical plate has one reset clock, even when approached in reverse. */
bool td_pressure_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS pressure_plate("
        " id INTEGER PRIMARY KEY,a TEXT NOT NULL REFERENCES world_record(id),"
        " b TEXT NOT NULL REFERENCES world_record(id),landing TEXT NOT NULL REFERENCES world_record(id),"
        " threshold INTEGER NOT NULL CHECK(threshold BETWEEN 1 AND 100000),"
        " dc INTEGER NOT NULL CHECK(dc BETWEEN 1 AND 30),"
        " dice INTEGER NOT NULL CHECK(dice BETWEEN 1 AND 4),"
        " reset INTEGER NOT NULL CHECK(reset BETWEEN 1 AND 86400),ready INTEGER NOT NULL DEFAULT 0,"
        " CHECK(a<b AND landing NOT IN(a,b)),UNIQUE(a,b));"
        "CREATE TABLE IF NOT EXISTS pressure_mass(actor TEXT PRIMARY KEY NOT NULL,"
        " pounds INTEGER NOT NULL CHECK(pounds BETWEEN 1 AND 100000));"
        "CREATE TABLE IF NOT EXISTS travel_separation("
        " npc_id TEXT PRIMARY KEY NOT NULL REFERENCES travel_party(npc_id) ON DELETE CASCADE);"
        "CREATE TABLE IF NOT EXISTS pressure_result("
        " command TEXT NOT NULL,plate INTEGER NOT NULL REFERENCES pressure_plate(id),"
        " at INTEGER NOT NULL,load REAL NOT NULL,actor TEXT NOT NULL,total INTEGER NOT NULL,"
        " damage INTEGER NOT NULL,location TEXT NOT NULL REFERENCES world_record(id),"
        " PRIMARY KEY(command,actor));",error);
}

static bool import_plate(sqlite3 *db, sqlite3_stmt *q, TdError *error)
{
    const char *a=td_column_text(q,0), *b=td_column_text(q,1);
    char left[TD_LOCATION_ID_SIZE],right[TD_LOCATION_ID_SIZE],landing[TD_LOCATION_ID_SIZE];
    char actual[TD_LOCATION_ID_SIZE],title[TD_MAX_NAME+1];
    if (!sqlite3_column_int(q,7) || !*a || !*b || !*td_column_text(q,2)
        || strlen(td_column_text(q,2))>TD_MAX_NAME || !td_find_location(db,a,left,error)
        || !td_find_location(db,b,right,error) || !td_find_location(db,td_column_text(q,2),landing,error)
        || !td_route(db,left,b,actual,title,error) || strcmp(actual,right)
        || !td_route(db,right,a,actual,title,error) || strcmp(actual,left)) return false;
    sqlite3_stmt *row=NULL;
    if (!td_prepare(db,&row,
        "INSERT INTO pressure_plate(a,b,landing,threshold,dc,dice,reset)"
        " SELECT min(?1,?2),max(?1,?2),?3,?4,?5,?6,?7 WHERE NOT EXISTS"
        " (SELECT 1 FROM water_channel WHERE origin=?1 AND destination=?2)",error)) return false;
    td_bind_text(row,1,left);
    td_bind_text(row,2,right);
    td_bind_text(row,3,landing);
    for (int i=3;i<7;i++) sqlite3_bind_int64(row,i+1,sqlite3_column_int64(q,i));
    bool ok=td_step_done(db,row,error) && sqlite3_changes(db)==1;
    sqlite3_finalize(row);
    return ok;
}

/* With no equipment row the original mass is a complete dressed total.
 * Install the extension only for split weights, including on older saves.
 * Neither lookup nor ordinary travel performs a schema change. */
bool td_companion_weight(sqlite3 *db, const char *id, const char *definition, TdError *error)
{
    if (!td_valid_id(id)) return false;
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT ?1->>'$.bodyLb',CAST(round((?1->>'$.carriedLb')*100) AS INTEGER)"
        " WHERE json_type(?1)='object' AND (SELECT count(*) FROM json_each(?1))=2"
        " AND json_type(?1,'$.bodyLb')='integer' AND ?1->>'$.bodyLb' BETWEEN 1 AND 100000"
        " AND json_type(?1,'$.carriedLb') IN ('integer','real')"
        " AND ?1->>'$.carriedLb' BETWEEN 0 AND 100000-(?1->>'$.bodyLb')"
        " AND ?1->>'$.carriedLb'=round((?1->>'$.carriedLb')*100)/100.0",error)) return false;
    td_bind_text(q,1,definition);
    int rc=sqlite3_step(q);
    int body=rc==SQLITE_ROW ? sqlite3_column_int(q,0) : 0;
    int gear=rc==SQLITE_ROW ? sqlite3_column_int(q,1) : 0;
    sqlite3_finalize(q);
    if (!body || !td_prepare(db,&q,"INSERT INTO pressure_mass(actor,pounds) VALUES(?1,?2)",error))
        return false;
    td_bind_text(q,1,id);
    sqlite3_bind_int(q,2,body);
    bool ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    if (!ok || !td_execute(db,
        "CREATE TABLE IF NOT EXISTS companion_gear("
        " actor TEXT PRIMARY KEY NOT NULL REFERENCES pressure_mass(actor) ON DELETE CASCADE,"
        " hundredths_lb INTEGER NOT NULL CHECK(hundredths_lb BETWEEN 0 AND 9999900))",error)
        || !td_prepare(db,&q,"INSERT INTO companion_gear VALUES(?1,?2)",error)) return false;
    td_bind_text(q,1,id);
    sqlite3_bind_int(q,2,gear);
    ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    return ok;
}

bool td_pressure_import(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "WITH config AS (SELECT document,document->'$.treedalePressure' p FROM workshop)"
        " SELECT p IS NULL OR (json_type(document,'$.treedaleStart')='object'"
        " AND (SELECT count(*) FROM json_each(document) WHERE key='treedalePressure')=1"
        " AND json_type(p)='object' AND instr(p,'\\u0000')=0 AND (SELECT count(*) FROM json_each(p))=3"
        " AND json_type(p,'$.playerLb')='integer' AND json_type(p,'$.followersLb')='object'"
        " AND json_type(p,'$.plates')='array' AND json_array_length(p,'$.plates')>0) FROM config",error)) return false;
    bool ok=sqlite3_step(q)==SQLITE_ROW && sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    if (!ok) return td_fail(error,"Invalid treedalePressure configuration.");
    if (!td_prepare(db,&q,
        "WITH spec AS (SELECT document->'$.treedalePressure' p FROM workshop)"
        " SELECT '@player',p->>'$.playerLb',1 FROM spec WHERE p IS NOT NULL"
        " UNION ALL SELECT key,value,CASE type WHEN 'integer' THEN 1 WHEN 'object' THEN 2 ELSE 0 END"
        " FROM spec,json_each(p,'$.followersLb')",error)) return false;
    int rc;
    while ((rc=sqlite3_step(q))==SQLITE_ROW) {
        const char *id=td_column_text(q,0);
        if (sqlite3_column_int(q,2)==2) {
            if (!td_companion_weight(db,id,td_column_text(q,1),error)) break;
            continue;
        }
        sqlite3_stmt *row=NULL;
        if (!sqlite3_column_int(q,2) || (strcmp(id,"@player") && !td_valid_id(id))
            || !td_prepare(db,&row,"INSERT INTO pressure_mass VALUES(?1,?2)",error)) break;
        td_bind_text(row,1,id);
        sqlite3_bind_int64(row,2,sqlite3_column_int64(q,1));
        ok=td_step_done(db,row,error);
        sqlite3_finalize(row);
        if (!ok) break;
    }
    sqlite3_finalize(q);
    if (rc!=SQLITE_DONE) return td_fail(error,"Invalid pressure weight or follower ID.");
    if (!td_prepare(db,&q,
        "SELECT value->>0,value->>1,value->>2,value->>3,value->>4,value->>5,value->>6,"
        " type='array' AND json_array_length(value)=7"
        " AND json_type(value,'$[0]')='text' AND json_type(value,'$[1]')='text'"
        " AND json_type(value,'$[2]')='text' AND json_type(value,'$[3]')='integer'"
        " AND json_type(value,'$[4]')='integer' AND json_type(value,'$[5]')='integer'"
        " AND json_type(value,'$[6]')='integer'"
        " FROM workshop,json_each(document,'$.treedalePressure.plates')",error)) return false;
    while ((rc=sqlite3_step(q))==SQLITE_ROW)
        if (!import_plate(db,q,error)) break;
    sqlite3_finalize(q);
    return rc==SQLITE_DONE || td_fail(error,"Invalid pressure plate, route or landing.");
}

bool td_pressure_begin(TdCampaign *campaign, TdPlayState *state, const char *to,
                       TdPlayDice *dice, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(campaign->db,&q,
        "SELECT id,ready FROM pressure_plate WHERE a=min(?1,?2) AND b=max(?1,?2)",error)) return false;
    td_bind_text(q,1,state->location_id);
    td_bind_text(q,2,to);
    int rc=sqlite3_step(q);
    int ready=rc==SQLITE_ROW ? sqlite3_column_int(q,1) : 0;
    if (rc==SQLITE_ROW) dice->plate=sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    if (rc==SQLITE_DONE) return true;
    if (rc!=SQLITE_ROW) return td_fail(error,"Cannot inspect pressure route.");
    if (state->seconds<ready) return td_fail(error,"The crossing is still open underfoot.");
    if (!td_load_read(campaign,state,&state->combat_load,NULL,NULL,NULL,error)) return false;
    state->heavy_load=state->combat_load.heavily_encumbered;
    return !state->combat_load.unweighed_stacks || td_fail(error,"Resolve unknown carried weights first.");
}

static bool record_result(sqlite3 *db, TdPlayDice *dice, int at, double load, const char *actor,
                          int total, int damage, const char *location, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,"INSERT INTO pressure_result VALUES(?1,?2,?3,?4,?5,?6,?7,?8)",error)) return false;
    td_bind_text(q,1,dice->command->id);
    sqlite3_bind_int(q,2,dice->plate);
    sqlite3_bind_int(q,3,at);
    sqlite3_bind_double(q,4,load);
    td_bind_text(q,5,actor);
    sqlite3_bind_int(q,6,total);
    sqlite3_bind_int(q,7,damage);
    td_bind_text(q,8,location);
    bool ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    return ok;
}

/* Snapshot participants before resolving any consequences. The transient
   seats adapt the shared typed damage rules without starting initiative. */
static bool weigh(sqlite3 *db, const TdPlayState *before, TdEncounter *party,
                  double *pounds, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,"SELECT 1 FROM sqlite_schema WHERE type='table' AND name='companion_gear'",error))
        return false;
    int schema=sqlite3_step(q);
    sqlite3_finalize(q);
    if (schema!=SQLITE_DONE && schema!=SQLITE_ROW) return false;
    const char *equipment=schema==SQLITE_ROW ? "companion_gear" :
        "(SELECT NULL actor,0 hundredths_lb WHERE 0)";
    char *sql=sqlite3_mprintf(
        "SELECT t.npc_id,m.pounds,coalesce(g.hundredths_lb,0) FROM (SELECT '@player' npc_id UNION ALL"
        " SELECT npc_id FROM travel_party WHERE following) t"
        " LEFT JOIN pressure_mass m ON m.actor=t.npc_id LEFT JOIN %s g ON g.actor=t.npc_id"
        " ORDER BY t.npc_id<>'@player',t.npc_id",equipment);
    bool ok=sql && td_prepare(db,&q,sql,error);
    sqlite3_free(sql);
    if (!ok) return false;
    int rc,gear=0;
    while ((rc=sqlite3_step(q))==SQLITE_ROW) {
        if (party->count==TD_FIGHTERS_MAX || sqlite3_column_type(q,1)==SQLITE_NULL) break;
        *pounds+=sqlite3_column_int(q,1);
        gear+=sqlite3_column_int(q,2);
        TdFighter *f=&party->fighters[party->count];
        bool found;
        if (party->count && (!td_npc_load(db,td_column_text(q,0),&f->npc,&found,error)
            || !found || !f->npc.hp || f->npc.petrified || f->npc.travelling
            || strcmp(f->npc.location_id,before->location_id))) break;
        f->active=true;
        ++party->count;
    }
    sqlite3_finalize(q);
    *pounds+=gear/100.0;
    return rc==SQLITE_DONE || td_fail(error,"Check pressure weights, party size and follower availability.");
}

bool td_pressure_arrive(sqlite3 *db, const TdPlayState *before, TdPlayState *state,
                        TdPlayDice *dice, TdError *error)
{
    if (!dice->plate) return true;
    TdEncounter party={0};
    double load=state->combat_load.carried_lb;
    if (!weigh(db,before,&party,&load,error)) return false;
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT threshold,dc,dice,reset,landing,w.title FROM pressure_plate p"
        " JOIN world_record w ON w.id=p.landing WHERE p.id=?1",error)) return false;
    sqlite3_bind_int(q,1,dice->plate);
    if (sqlite3_step(q)!=SQLITE_ROW) {
        sqlite3_finalize(q);
        return td_fail(error,"Missing pressure plate.");
    }
    int threshold=sqlite3_column_int(q,0),dc=sqlite3_column_int(q,1);
    int count=sqlite3_column_int(q,2),delay=sqlite3_column_int(q,3);
    char landing[TD_LOCATION_ID_SIZE],title[TD_MAX_NAME+1],far[TD_LOCATION_ID_SIZE];
    if (sqlite3_column_bytes(q,4)>=TD_LOCATION_ID_SIZE || sqlite3_column_bytes(q,5)>TD_MAX_NAME) {
        sqlite3_finalize(q);
        return td_fail(error,"Invalid pressure landing.");
    }
    strcpy(landing,td_column_text(q,4));
    strcpy(title,td_column_text(q,5));
    strcpy(far,state->location_id);
    sqlite3_finalize(q);
    if (load<threshold) return true;
    if (state->seconds>INT_MAX-delay) return td_fail(error,"Plate reset exceeds campaign clock.");
    if (!td_prepare(db,&q,"UPDATE pressure_plate SET ready=?1 WHERE id=?2",error)) return false;
    sqlite3_bind_int(q,1,state->seconds+delay);
    sqlite3_bind_int(q,2,dice->plate);
    bool ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    if (!ok) return false;

    for (int i=0;i<party.count;i++) {
        TdNpc *npc=&party.fighters[i].npc;
        int total,damage=0;
        bool saved;
        if (i) {
            int face;
            if (!td_expedition_roll(dice,20,&face,error)) return false;
            total=face+td_fighter_save_modifier(state,&party,i,TD_DEX);
            saved=total>=dc;
        } else {
            TdEdge edge=state->heavy_load ? TD_DISADVANTAGE : TD_NORMAL;
            if (!td_resolve_save(dice,td_actor_save_modifier(&state->actor,TD_DEX),dc,edge,&total,&saved,error))
                return false;
            dice->plate_save=total;
            dice->plate_triggered=true;
            dice->fell=!saved;
        }
        if (!saved) {
            int raw=0;
            for (int j=0;j<count;j++) {
                int face;
                if (i) {
                    if (!td_expedition_roll(dice,6,&face,error)) return false;
                } else if (!(face=td_play_die(dice,6,error))) return false;
                raw+=face;
            }
            damage=td_encounter_delayed_damage(state,&party,dice,i,raw,TD_BLUDGEONING,error);
            if (damage<0) return false;
        }
        const char *destination=saved ? far : landing;
        if (!record_result(db,dice,state->seconds,load,i ? npc->id : "@player",total,damage,destination,error))
            return false;
        if (i) {
            strcpy(npc->location_id,destination);
            if (!td_npc_update(db,npc,error)) return false;
        } else if (!saved) {
            strcpy(state->location_id,landing);
            strcpy(state->place,title);
        }
    }
    /* Only involuntary separation permits an independent journey while
       membership remains active. Mark it before regroup_followers sets stay. */
    if (!td_prepare(db,&q,"INSERT INTO travel_separation SELECT npc_id FROM travel_party t"
        " JOIN npc_combatant n ON n.id=t.npc_id WHERE following AND n.hp>0 AND n.location_id<>?1",error))
        return false;
    td_bind_text(q,1,state->location_id);
    ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    if (!ok) return false;
    snprintf(dice->result->message,sizeof dice->result->message,
             dice->fell ? "The floor opens. You fall to %s." : "The floor opens. You reach %s.",state->place);
    return true;
}

bool td_pressure_read(const char *save, const char *id, void (*receive)(const char *), TdError *error)
{
    if (!save || !receive || (id && !td_valid_id(id))) return td_fail(error,"Invalid pressure request.");
    TdCampaign campaign={0};
    sqlite3_stmt *q=NULL;
    const char *sql=
        "WITH action AS (SELECT id FROM game_event WHERE ?1 IS NULL OR id=?1 ORDER BY sequence DESC LIMIT 1)"
        " SELECT json_object('command',action.id,'plates',json((SELECT json_group_array(json_object("
        " 'id',p.id,'from',a.title,'to',b.title,'landing',l.title,'thresholdLb',threshold,'dc',dc,"
        " 'remaining',max(0,ready-s.seconds))) FROM pressure_plate p JOIN world_record a ON a.id=p.a"
        " JOIN world_record b ON b.id=p.b JOIN world_record l ON l.id=p.landing CROSS JOIN play_state s)),"
        " 'separated',json((SELECT json_group_array(json_object('actor',n.id,'hp',n.hp,"
        " 'location',CASE WHEN j.npc_id IS NULL THEN w.title END,'travelingTo',d.title))"
        " FROM travel_separation s JOIN npc_combatant n ON n.id=s.npc_id"
        " JOIN world_record w ON w.id=n.location_id LEFT JOIN npc_journey j ON j.npc_id=n.id AND j.travelling"
        " LEFT JOIN world_record d ON d.id=j.destination)),"
        " 'results',json((SELECT json_group_array(json_object('plate',r.plate,'at',r.at,'actor',r.actor,"
        " 'loadLb',r.load,'total',r.total,'damage',r.damage,'location',w.title)) FROM pressure_result r"
        " JOIN world_record w ON w.id=r.location WHERE command=action.id))) FROM action";
    bool ok=td_dm_begin(&campaign,save,false) && td_prepare(campaign.db,&q,sql,error);
    if (ok) {
        if (id) td_bind_text(q,1,id);
        ok=sqlite3_step(q)==SQLITE_ROW && sqlite3_column_text(q,0);
        if (ok) receive(td_column_text(q,0));
    }
    sqlite3_finalize(q);
    sqlite3_close(campaign.db);
    return ok || td_fail(error,"No matching command in this save.");
}

/* Only the final step of a DM-adjudicated solo ascent. The shaft is never
 * installed as a walking exit. Enter at the correct side of the upper lip. */
bool td_pressure_ascend(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    sqlite3_stmt *q=NULL;
    const char *sql=
        "SELECT w.id,w.title,CASE WHEN w.id=p.a THEN p.b ELSE p.a END"
        " FROM pressure_plate p JOIN world_record w ON w.id IN (p.a,p.b)"
        " LEFT JOIN scene_map m ON m.location=p.landing"
        " WHERE p.landing=?1 AND w.title=?2 COLLATE NOCASE AND p.ready>?3"
        " AND (m.location IS NULL OR m.current_area=m.start_area)"
        " AND NOT EXISTS(SELECT 1 FROM travel_party WHERE following)"
        " AND NOT EXISTS(SELECT 1 FROM expedition_leg)"
        " AND (SELECT count(*) FROM pressure_plate WHERE landing=?1)=1";
    if (state->seconds>INT_MAX-6 || !td_prepare(db,&q,sql,error)) return false;
    td_bind_text(q,1,state->location_id);
    td_bind_text(q,2,dice->command->target);
    sqlite3_bind_int(q,3,state->seconds+6);
    bool ok=sqlite3_step(q)==SQLITE_ROW;
    if (ok) {
        char destination[TD_LOCATION_ID_SIZE];
        strcpy(destination,td_column_text(q,0));
        strcpy(state->place,td_column_text(q,1));
        strcpy(dice->ascent_from,td_column_text(q,2));
        sqlite3_finalize(q);
        strcpy(state->location_id,destination);
        state->seconds+=6;
        snprintf(dice->result->message,sizeof dice->result->message,"You reach the lip at %s.",state->place);
        return true;
    }
    sqlite3_finalize(q);
    return td_fail(error,"Finish an adjudicated solo ascent from a single open shaft to its lip.");
}
