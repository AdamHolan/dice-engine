#include "game_internal.h"

#include <string.h>

/* Home is a reference, never a second copy of mutable NPC state. */
bool td_residents_schema(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS expedition_population("
        " ordinal INTEGER PRIMARY KEY CHECK(ordinal BETWEEN 1 AND 20), token TEXT UNIQUE NOT NULL,"
        " home TEXT NOT NULL REFERENCES world_record(id), dice INTEGER NOT NULL CHECK(dice BETWEEN 1 AND 4),"
        " sides INTEGER NOT NULL CHECK(sides BETWEEN 1 AND 20));"
        "CREATE TABLE IF NOT EXISTS expedition_resident("
        " npc_id TEXT PRIMARY KEY NOT NULL REFERENCES npc_combatant(id),"
        " token TEXT NOT NULL REFERENCES expedition_population(token), roams INTEGER NOT NULL CHECK(roams IN (0,1)));"
        "CREATE INDEX IF NOT EXISTS resident_group ON expedition_resident(token);"
        "CREATE TABLE IF NOT EXISTS expedition_selection("
        " seq INTEGER PRIMARY KEY REFERENCES expedition_check(seq) ON DELETE CASCADE,"
        " token TEXT NOT NULL REFERENCES expedition_population(token),"
        " requested INTEGER NOT NULL, rolls TEXT NOT NULL, selected TEXT NOT NULL)",error);
}

static bool residents(sqlite3 *db, const char *token, const char *home, const char *list,
                      int seconds, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,
        "SELECT value->>'$.id',value->>'$.name',value->>'$.profile',value->>'$.roams',"
        " type='object' AND (SELECT count(*) FROM json_each(r.value))=4"
        " AND json_type(value,'$.id')='text' AND json_type(value,'$.name')='text'"
        " AND json_type(value,'$.profile')='text' AND json_type(value,'$.roams') IN ('true','false')"
        " FROM json_each(?1) r",error)) return false;
    td_bind_text(q,1,list);
    int rc;
    while ((rc=sqlite3_step(q))==SQLITE_ROW) {
        TdNpc npc;
        const char *id=td_column_text(q,0);
        if (!sqlite3_column_int(q,4) || !strcmp(id,TD_SPIRIT_ID)
            || !td_npc_profile(&npc,id,td_column_text(q,1),td_column_text(q,2),-1,-1,-1,error)
            || !td_place_profile(db,&npc,home,seconds,error)) break;
        sqlite3_stmt *row = NULL;
        if (!td_prepare(db,&row,"INSERT INTO expedition_resident VALUES(?1,?2,?3)",error)) break;
        td_bind_text(row,1,id);
        td_bind_text(row,2,token);
        sqlite3_bind_int(row,3,sqlite3_column_int(q,3));
        bool ok=td_step_done(db,row,error);
        sqlite3_finalize(row);
        if (!ok) break;
    }
    sqlite3_finalize(q);
    return rc==SQLITE_DONE;
}

bool td_residents_import(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,
        "SELECT p.key+1,p.value->>'$.id',p.value->>'$.home',p.value->>'$.count[0]',p.value->>'$.count[1]',"
        " p.value->'$.residents',document->>'$.treedaleStart.seconds',"
        " p.type='object' AND (SELECT count(*) FROM json_each(p.value))=4"
        " AND json_type(p.value,'$.id')='text' AND json_type(p.value,'$.home')='text'"
        " AND json_type(p.value,'$.count')='array' AND json_array_length(p.value,'$.count')=2"
        " AND json_type(p.value,'$.count[0]')='integer' AND json_type(p.value,'$.count[1]')='integer'"
        " AND json_type(p.value,'$.residents')='array' AND json_array_length(p.value,'$.residents') BETWEEN 1 AND 20"
        " FROM workshop,json_each(document,'$.treedaleExpedition.populations') p",error)) return false;
    int rc;
    while ((rc=sqlite3_step(q))==SQLITE_ROW) {
        const char *token=td_column_text(q,1);
        char home[TD_LOCATION_ID_SIZE];
        if (!sqlite3_column_int(q,7) || !td_valid_id(token)
            || !td_find_location(db,td_column_text(q,2),home,error)) break;
        sqlite3_stmt *row=NULL;
        if (!td_prepare(db,&row,"INSERT INTO expedition_population VALUES(?1,?2,?3,?4,?5)",error)) break;
        sqlite3_bind_int(row,1,sqlite3_column_int(q,0));
        td_bind_text(row,2,token);
        td_bind_text(row,3,home);
        sqlite3_bind_int64(row,4,sqlite3_column_int64(q,3));
        sqlite3_bind_int64(row,5,sqlite3_column_int64(q,4));
        bool ok=td_step_done(db,row,error);
        sqlite3_finalize(row);
        if (!ok || !residents(db,token,home,td_column_text(q,5),sqlite3_column_int(q,6),error)) break;
    }
    sqlite3_finalize(q);
    return rc==SQLITE_DONE || td_fail(error,"Invalid expedition population, resident or home.");
}

/* One possible outcome consumes no die. The same private stream supplies
 * the trigger, population, count and successive ranks without replacement. */
bool td_expedition_roll(TdPlayDice *dice, int sides, int *face, TdError *error)
{
    if (sides==1) {
        *face=1;
        return true;
    }
    const TdGameCommand *cmd=dice->command;
    *face=cmd->face_count ? (dice->next<cmd->face_count ? cmd->faces[dice->next] : 0)
                          : td_random_die(sides);
    if (*face<1 || *face>sides) return td_fail(error,"Missing or invalid expedition d%d.",sides);
    ++dice->next;
    return true;
}

static bool dispatch(sqlite3 *db, const char *token, const char *location, int rank,
                     sqlite3_str *selected, TdError *error)
{
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "UPDATE npc_combatant SET location_id=?2 WHERE id=(SELECT r.npc_id " TD_AVAILABLE_RESIDENTS
        " AND r.token=?1 AND p.home<>?2 ORDER BY r.npc_id LIMIT 1 OFFSET ?3) RETURNING id",error)) return false;
    td_bind_text(q,1,token);
    td_bind_text(q,2,location);
    sqlite3_bind_int(q,3,rank-1);
    bool ok=sqlite3_step(q)==SQLITE_ROW;
    if (ok) {
        /* Validated IDs contain only alphanumerics, underscores and hyphens. */
        sqlite3_str_appendf(selected,"%s\"%s\"",sqlite3_str_length(selected)>1?",":"",td_column_text(q,0));
        ok=td_step_done(db,q,error);
    }
    sqlite3_finalize(q);
    return ok || td_fail(error,"Could not dispatch resident.");
}

bool td_residents_draw(sqlite3 *db, TdPlayDice *dice, sqlite3_int64 seq, const char *location,
                       int groups, bool *drawn, TdError *error)
{
    int index;
    if (!td_expedition_roll(dice,groups,&index,error)) return false;
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT token,dice,sides,(SELECT count(*) " TD_AVAILABLE_RESIDENTS
        " AND p.ordinal=?1 AND p.home<>?2) FROM expedition_population WHERE ordinal=?1",error)) return false;
    sqlite3_bind_int(q,1,index);
    td_bind_text(q,2,location);
    if (sqlite3_step(q)!=SQLITE_ROW) {
        sqlite3_finalize(q);
        return td_fail(error,"Missing expedition population.");
    }
    char token[TD_MAX_ACTOR_ID+1];
    strcpy(token,td_column_text(q,0));
    int count=sqlite3_column_int(q,1), sides=sqlite3_column_int(q,2), left=sqlite3_column_int(q,3);
    sqlite3_finalize(q);

    int requested=0;
    bool ok=true;
    sqlite3_str *rolls=sqlite3_str_new(db), *selected=sqlite3_str_new(db);
    sqlite3_str_appendall(rolls,"[");
    sqlite3_str_appendall(selected,"[");
    for (int i=0; i<count; ++i) {
        int face;
        ok=td_expedition_roll(dice,sides,&face,error);
        if (!ok) break;
        sqlite3_str_appendf(rolls,"%s%d",i?",":"",face);
        requested+=face;
    }
    *drawn=left>0;
    for (int i=0; ok && i<requested && left>0; ++i,--left) {
        int rank;
        ok=td_expedition_roll(dice,left,&rank,error) && dispatch(db,token,location,rank,selected,error);
    }
    sqlite3_str_appendall(rolls,"]");
    sqlite3_str_appendall(selected,"]");
    char *faces=sqlite3_str_finish(rolls), *ids=sqlite3_str_finish(selected);
    if (ok && td_prepare(db,&q,"INSERT INTO expedition_selection VALUES(?1,?2,?3,?4,?5)",error)) {
        sqlite3_bind_int64(q,1,seq);
        td_bind_text(q,2,token);
        sqlite3_bind_int(q,3,requested);
        td_bind_text(q,4,faces);
        td_bind_text(q,5,ids);
        ok=td_step_done(db,q,error);
        sqlite3_finalize(q);
    } else ok=false;
    sqlite3_free(faces);
    sqlite3_free(ids);
    return ok;
}
