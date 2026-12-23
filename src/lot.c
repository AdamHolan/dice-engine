#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The source, unspent batch, cumulative fees and purse credits partition
 * the original value. The enclosing play transaction owns all writes. */
bool td_lot_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS coin_lot("
        " id TEXT PRIMARY KEY NOT NULL,location TEXT NOT NULL REFERENCES scene_map(location),prop TEXT NOT NULL,"
        " coins INTEGER NOT NULL CHECK(coins BETWEEN 1 AND 1000000),unit INTEGER NOT NULL CHECK(unit IN (1,10,100)),"
        " rate INTEGER NOT NULL CHECK(rate BETWEEN 0 AND 99),collector TEXT REFERENCES service_offer(id),"
        " taken INTEGER NOT NULL DEFAULT 0 CHECK(taken BETWEEN 0 AND coins),"
        " held INTEGER NOT NULL DEFAULT 0 CHECK(held>=0),stamped INTEGER NOT NULL DEFAULT 0 CHECK(stamped IN (0,1)),"
        " paid INTEGER NOT NULL DEFAULT 0 CHECK(paid>=0),settled INTEGER NOT NULL DEFAULT 0 CHECK(settled>=0),"
        " CHECK(taken*unit=held+paid+settled), UNIQUE(location,prop));",error);
}

bool td_lots_prepare(sqlite3 *db, const char *location, const char *doc, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT value->>'$.lot',value->>'$.collector',"
        " json_type(value,'$.lot')='text' AND instr(value->>'$.lot',char(0))=0"
        " AND json_type(value,'$.coins')='integer' AND json_type(value,'$.unitCp')='integer'"
        " AND json_type(value,'$.taxPercent')='integer' AND CASE WHEN value->>'$.taxPercent'=0"
        " THEN json_type(value,'$.collector') IS NULL ELSE json_type(value,'$.collector')='text'"
        " AND instr(value->>'$.collector',char(0))=0 END"
        " FROM json_each(?1,'$.layout.discoveries') WHERE json_type(value,'$.lot') IS NOT NULL"
        " OR json_type(value,'$.collector') IS NOT NULL OR json_type(value,'$.coins') IS NOT NULL"
        " OR json_type(value,'$.taxPercent') IS NOT NULL OR json_type(value,'$.unitCp') IS NOT NULL",error)) return false;
    td_bind_text(q,1,doc);
    int rc;
    while ((rc=sqlite3_step(q))==SQLITE_ROW) {
        if (!sqlite3_column_int(q,2) || !td_valid_id(td_column_text(q,0))
            || (sqlite3_column_type(q,1)!=SQLITE_NULL && !td_valid_id(td_column_text(q,1)))) break;
    }
    sqlite3_finalize(q);
    if (rc!=SQLITE_DONE) return td_fail(error,"Invalid discovery coin lot.");
    if (!td_prepare(db,&q,
        "INSERT INTO coin_lot(id,location,prop,coins,unit,rate,collector)"
        " SELECT value->>'$.lot',?2,value->>'$.object',value->>'$.coins',value->>'$.unitCp',"
        " value->>'$.taxPercent',value->>'$.collector' FROM json_each(?1,'$.layout.discoveries')"
        " WHERE json_type(value,'$.lot') IS NOT NULL",error)) return false;
    td_bind_text(q,1,doc);
    td_bind_text(q,2,location);
    bool ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    return ok;
}

static bool recoverable(sqlite3 *db, const char *id, const char *location, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT 1 FROM coin_lot l JOIN scene_map m ON m.location=l.location"
        " JOIN scene_placement p ON p.location=m.location AND p.prop=l.prop AND p.area=m.current_area"
        " JOIN dm_fact f ON f.scene=m.id AND f.revision=m.revision AND f.kind='sighting'"
        " AND f.fact->>'$.evidence.observer'='player' AND f.fact->>'$.evidence.subject'='prop:'||l.prop"
        " AND f.content->>'$.discovery' IS NOT NULL WHERE l.id=?1 AND l.location=?2",error)) return false;
    td_bind_text(q,1,id);
    td_bind_text(q,2,location);
    bool ok=sqlite3_step(q)==SQLITE_ROW;
    sqlite3_finalize(q);
    return ok || td_fail(error,"No accessible find here.");
}

static bool present(sqlite3 *db, const char *npc, const char *location, char *name, size_t size, TdError *error)
{
    bool together=false;
    if (!td_scout_together(db,npc,&together,error)) return false;
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,"SELECT json_quote(n.name) FROM travel_party t JOIN npc_combatant n ON n.id=t.npc_id"
        " WHERE n.id=?1 AND n.location_id=?2 AND n.hp>0",error)) return false;
    td_bind_text(q,1,npc);
    td_bind_text(q,2,location);
    bool ok=together && sqlite3_step(q)==SQLITE_ROW;
    if (ok && (size_t)sqlite3_column_bytes(q,0)<size) strcpy(name,td_column_text(q,0));
    else ok=false;
    sqlite3_finalize(q);
    return ok || td_fail(error,"Reunite with the living party member first.");
}

static int amount(const char *text)
{
    if (!text || !*text || strlen(text)>9 || text[strspn(text,"0123456789")]) return 0;
    return atoi(text);
}

bool td_lot(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *action=dice->command->action, *target=dice->command->target;
    bool take=!strcmp(action,"recover-lot"), declare=!strcmp(action,"declare-lot");
    char id[TD_MAX_ACTOR_ID+1], npc[TD_MAX_ACTOR_ID+1]="";
    size_t len=strcspn(target," ");
    if (len>=sizeof id) return td_fail(error,"Invalid lot ID.");
    memcpy(id,target,len);
    id[len]=0;
    const char *arg=target[len] ? target+len+1 : NULL;
    if (!td_valid_id(id) || (declare && arg)) return td_fail(error,"Invalid lot request.");
    if (take && !recoverable(db,id,state->location_id,error)) return false;

    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT coins,unit,rate,taken,held,stamped,paid,settled,EXISTS("
        " SELECT 1 FROM service_offer s JOIN scene_map m ON s.location=m.location AND s.area=m.current_area"
        " WHERE s.id=l.collector AND s.location=?2) FROM coin_lot l WHERE id=?1",error)) return false;
    td_bind_text(q,1,id);
    td_bind_text(q,2,state->location_id);
    if (sqlite3_step(q)!=SQLITE_ROW) {
        sqlite3_finalize(q);
        return td_fail(error,"No available lot.");
    }
    int coins=sqlite3_column_int(q,0), unit=sqlite3_column_int(q,1), rate=sqlite3_column_int(q,2);
    int taken=sqlite3_column_int(q,3), held=sqlite3_column_int(q,4), stamped=sqlite3_column_int(q,5);
    int paid=sqlite3_column_int(q,6), settled=sqlite3_column_int(q,7), desk=sqlite3_column_int(q,8);
    sqlite3_finalize(q);
    char payee[6*TD_MAX_NAME+3]="null";
    int tax=0, share=0, credit=0, count=0;
    if (take) {
        count=amount(arg);
        if (!count || count>coins-taken || (stamped && rate)) return td_fail(error,"Cannot recover that quantity.");
        taken+=count;
        held+=count*unit;
        stamped=!rate;
    } else if (!held) {
        return td_fail(error,"No available lot.");
    } else if (declare) {
        if (!desk || stamped) return td_fail(error,"No levy due here.");
        /* Round cumulative liability up to a copper, independent of batch size. */
        tax=(int)(((int64_t)taken*unit*rate+99)/100)-paid;
        held-=tax;
        paid+=tax;
        stamped=held>0;
    } else {
        if (!stamped) return td_fail(error,"Clear the lot before settlement.");
        if (arg) {
            if (strncmp(arg,"npc:",4)) return td_fail(error,"Expected npc:ID CP.");
            arg+=4;
            len=strcspn(arg," ");
            if (len>=sizeof npc || !arg[len]) return td_fail(error,"Expected npc:ID CP.");
            memcpy(npc,arg,len);
            npc[len]=0;
            share=amount(arg+len+1);
            if (!td_valid_id(npc) || !share || share>held) return td_fail(error,"Invalid share.");
            if (!present(db,npc,state->location_id,payee,sizeof payee,error)
                || !td_npc_coins(db,npc,share,NULL,error)) return false;
        }
        credit=held-share;
        if (!td_player_coins(state,credit,NULL,error)) return false;
        settled+=held;
        held=stamped=0;
    }
    if (!td_prepare(db,&q,"UPDATE coin_lot SET taken=?2,held=?3,stamped=?4,paid=?5,settled=?6 WHERE id=?1",error))
        return false;
    td_bind_text(q,1,id);
    sqlite3_bind_int(q,2,taken);
    sqlite3_bind_int(q,3,held);
    sqlite3_bind_int(q,4,stamped);
    sqlite3_bind_int(q,5,paid);
    sqlite3_bind_int(q,6,settled);
    bool ok=td_step_done(db,q,error);
    sqlite3_finalize(q);
    if (!ok) return false;
    int written=snprintf(dice->lot,sizeof dice->lot,
        "{\"id\":\"%s\",\"unitCp\":%d,\"recovered\":%d,\"heldCp\":%d,\"stamped\":%s,"
        "\"taxCp\":%d,\"playerCp\":%d,\"shareCp\":%d,\"recipient\":%s}",
        id,unit,count,held,stamped?"true":"false",tax,credit,share,payee);
    if (written<0 || (size_t)written>=sizeof dice->lot) return td_fail(error,"Lot receipt too long.");
    strcpy(dice->result->message,take ? "Coins recovered." : declare ? "Levy accounted for." : "Lot settled.");
    return true;
}
