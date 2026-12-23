#include "game_internal.h"

#include <string.h>

/* Each operation extends exactly the current pin. The immutable first draft
 * and ordered deltas are history. Native readers use the materialized draft. */
typedef struct {
    sqlite3 *db;
    const char *doc, *id;
    TdError *error;
} Expansion;

static bool query(Expansion *e, sqlite3_stmt **s, const char *sql)
{
    if (!td_prepare(e->db, s, sql, e->error)) return false;
    td_bind_text(*s, 1, e->doc);
    if (sqlite3_bind_parameter_count(*s)>1) td_bind_text(*s, 2, e->id);
    return true;
}

static bool run(Expansion *e, const char *sql)
{
    sqlite3_stmt *s = NULL;
    if (!query(e, &s, sql)) return false;
    bool ok = td_step_done(e->db, s, e->error);
    sqlite3_finalize(s);
    return ok;
}

static bool valid(Expansion *e, const char *sql, const char *why)
{
    sqlite3_stmt *s = NULL;
    if (!query(e, &s, sql)) return false;
    bool ok = sqlite3_step(s)==SQLITE_ROW && sqlite3_column_int(s,0);
    sqlite3_finalize(s);
    return ok || td_fail(e->error, "%s", why);
}

static bool contract(Expansion *e)
{
    return valid(e,
        "SELECT json_type(?1)='object' AND instr(?1,'\\u0000')=0"
        " AND json_type(?1,'$.scene_id')='text' AND json_type(?1,'$.revision')='integer'"
        " AND NOT EXISTS(SELECT 1 FROM json_tree(?1) GROUP BY parent,key HAVING count(*)>1)"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1) WHERE key NOT IN ('scene_id','revision','add','scene','seconds','npcs','die'))"
        " AND coalesce(json_type(?1,'$.add'),'object')='object'"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.add') WHERE NOT"
        " ((key='objects' AND type='array') OR (key='layout' AND type='object')))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.add.layout') WHERE type<>'array'"
        " OR key NOT IN ('areas','links','placements','entrances','discoveries'))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.add.objects') WHERE json_type(value,'$.blocks_exit') IS NOT NULL"
        " AND value->>'$.blocks_exit' IS NOT ?1->>'$.scene.location')"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.add.layout.discoveries') d,json_each(d.value) f"
        " WHERE f.key NOT IN ('object','dc','detail'))"
        " AND (json_type(?1,'$.die') IS NULL OR (json_type(?1,'$.die')='integer' AND ?1->>'$.die' BETWEEN 2 AND 100))"
        " AND (json_type(?1,'$.npcs') IS NULL OR (json_type(?1,'$.npcs')='array' AND json_array_length(?1,'$.npcs') BETWEEN 1 AND 12))"
        " AND (json_type(?1,'$.npcs') IS NOT NULL OR json_array_length(?1,'$.add.objects')>0"
        " OR EXISTS(SELECT 1 FROM json_each(?1,'$.add.layout') WHERE json_array_length(value)>0))"
        " AND ((json_type(?1,'$.scene') IS NULL AND json_type(?1,'$.seconds') IS NULL"
        " AND coalesce(json_array_length(?1,'$.add.layout.entrances'),0)=0)"
        " OR (json_type(?1,'$.scene')='object' AND json_type(?1,'$.seconds')='integer'"
        " AND ?1->>'$.seconds' BETWEEN 1 AND 86400 AND json_array_length(?1,'$.add.layout.entrances')=1"
        " AND json_array_length(?1,'$.scene.layout.entrances')=1"
        " AND ?1->>'$.scene.location'=?1->>'$.add.layout.entrances[0].destination'"
        " AND NOT EXISTS(SELECT 1 FROM world_record WHERE kind='location' AND title=?1->>'$.scene.location' COLLATE NOCASE)))",
        "Invalid expansion. Add mapped content, optionally with one new reciprocal route.")
        && valid(e,
        "SELECT m.id=?1->>'$.scene_id' AND m.revision=?1->>'$.revision'"
        " AND NOT EXISTS(SELECT 1 FROM encounter) AND NOT EXISTS(SELECT 1 FROM game_event WHERE id=?2)"
        " AND NOT EXISTS(SELECT 1 FROM check_event WHERE id=?2) AND NOT EXISTS(SELECT 1 FROM dm_receipt WHERE id=?2)"
        " FROM play_state p JOIN scene_map m ON p.location_id=m.location",
        "Check current scene, revision, combat and request ID.");
}

#define DEST "('location/expansion/'||(?1->>'$.scene.scene_id'))"
#define HERE "(SELECT location_id FROM play_state)"

static bool neighbor(Expansion *e, const char *scene)
{
    return run(e, "INSERT INTO world_record SELECT " DEST ",'location',?1->>'$.scene.location',0,"
                  "json_object('name',?1->>'$.scene.location','connections',json_array(title))"
                  " FROM world_record WHERE id=" HERE)
        && run(e, "UPDATE world_record SET body=json_insert(json_insert(body,'$.connections',json('[]')),"
                  "'$.connections[#]',?1->>'$.scene.location') WHERE id=" HERE)
        && run(e, "INSERT INTO route_time VALUES(" HERE "," DEST ",?1->>'$.seconds'),"
                  "(" DEST "," HERE ",?1->>'$.seconds')")
        && run(e, "INSERT INTO expedition_area(location,on_entry) SELECT " DEST ",0 FROM expedition_area WHERE location=" HERE)
        && td_prepare_scene_tx(e->db, scene, false, e->error);
}

/* Paths come only from the allowlist above. Append in author order. */
static bool merge(Expansion *e, char **draft)
{
    sqlite3_stmt *rows=NULL, *append=NULL;
    bool ok = query(e,&rows,
        "SELECT '$.objects[#]',value,type FROM json_each(?1,'$.add.objects') UNION ALL"
        " SELECT '$.layout.'||a.key||'[#]',b.value,b.type FROM json_each(?1,'$.add.layout') a,json_each(a.value) b")
        && td_prepare(e->db,&append,
            "SELECT json_insert(CASE WHEN ?2='$.layout.discoveries[#]' THEN"
            " json_insert(?1,'$.layout.discoveries',json('[]')) ELSE ?1 END,?2,json(?3))",e->error);
    int rc=SQLITE_ERROR;
    while (ok && (rc=sqlite3_step(rows))==SQLITE_ROW) {
        sqlite3_reset(append);
        td_bind_text(append,1,*draft);
        td_bind_text(append,2,td_column_text(rows,0));
        td_bind_text(append,3,td_column_text(rows,1));
        ok = !strcmp(td_column_text(rows,2),"object") && sqlite3_step(append)==SQLITE_ROW
            && sqlite3_column_bytes(append,0)<=TD_SCENE_DRAFT_MAX;
        if (ok) {
            char *next=sqlite3_mprintf("%s",td_column_text(append,0));
            sqlite3_reset(append);
            sqlite3_clear_bindings(append);
            sqlite3_free(*draft);
            *draft=next;
            ok=next!=NULL;
        }
    }
    sqlite3_finalize(rows);
    sqlite3_finalize(append);
    return (ok && rc==SQLITE_DONE) || td_fail(e->error,"Invalid or oversized mapped additions.");
}

static bool residents(Expansion *e)
{
    sqlite3_stmt *s=NULL;
    if (!query(e,&s,
        "SELECT value->>'$.id',value->>'$.name',value->>'$.profile',value->>'$.hp',location_id,seconds,"
        " type='object' AND json_type(value,'$.id')='text' AND json_type(value,'$.name')='text'"
        " AND json_type(value,'$.profile')='text' AND json_type(value,'$.hp')='integer'"
        " AND value->>'$.hp' BETWEEN 1 AND 999 AND (SELECT count(*) FROM json_each(n.value))=4"
        " AND NOT EXISTS(SELECT 1 FROM expedition_member WHERE npc_id=n.value->>'$.id')"
        " FROM play_state,json_each(?1,'$.npcs') n")) return false;
    int rc;
    bool ok=true;
    while ((rc=sqlite3_step(s))==SQLITE_ROW) {
        TdNpc npc;
        if (!sqlite3_column_int(s,6)) { ok=td_fail(e->error,"Invalid or reserved resident."); break; }
        ok=td_npc_profile(&npc,td_column_text(s,0),td_column_text(s,1),td_column_text(s,2),
                          sqlite3_column_int(s,3),0,0,e->error)
            && td_place_profile(e->db,&npc,td_column_text(s,4),sqlite3_column_int(s,5),e->error);
        if (!ok) break;
    }
    sqlite3_finalize(s);
    return ok && (rc==SQLITE_DONE || td_fail(e->error,"Cannot prepare residents."));
}

static bool apply(Expansion *e, char **body)
{
    sqlite3_stmt *s=NULL;
    if (!contract(e) || !run(e,
        "INSERT INTO scene_expansion SELECT ?2,json(?1),m.location,CASE WHEN NOT EXISTS"
        " (SELECT 1 FROM scene_expansion x WHERE x.location=m.location) THEN m.draft END"
        " FROM scene_map m WHERE m.location=" HERE)
        || !query(e,&s,"SELECT draft,coalesce(?1->'$.add','{}'),?1->'$.scene',?1->>'$.die'"
                      " FROM scene_map WHERE location=" HERE)) return false;
    bool ok=sqlite3_step(s)==SQLITE_ROW;
    int die=ok ? sqlite3_column_int(s,3) : 0;
    char *draft=ok ? sqlite3_mprintf("%s",td_column_text(s,0)) : NULL;
    ok=draft && merge(e,&draft) && (sqlite3_column_type(s,2)==SQLITE_NULL || neighbor(e,td_column_text(s,2)))
        && td_scene_extend_tx(e->db,draft,false,td_column_text(s,1),e->error);
    sqlite3_free(draft);
    sqlite3_finalize(s);
    if (!ok || !valid(e,
        "WITH RECURSIVE reach(loc,id) AS (SELECT location,start_area FROM scene_map WHERE location IN (" HERE "," DEST ")"
        " UNION SELECT loc,CASE WHEN l.a=r.id THEN l.b ELSE l.a END FROM reach r JOIN scene_link l"
        " ON l.location=r.loc AND r.id IN (l.a,l.b)) SELECT NOT EXISTS(SELECT 1 FROM scene_area"
        " WHERE location IN (" HERE "," DEST ") AND (location,id) NOT IN (SELECT * FROM reach))",
        "Disconnected expansion.") || !residents(e)) return false;
    int roll=die ? td_random_die(die) : 0;
    if (die && !roll) return td_fail(e->error,"No random source for expansion.");
    *body=sqlite3_mprintf("{\"id\":\"%s\",\"expanded\":true,\"roll\":%d}",e->id,roll);
    return *body && td_dm_store(e->db,e->id,*body);
}

bool td_dm_expand(const char *save, const char *id, const char *document,
                  void (*receive)(const char *), TdError *error)
{
    TdCampaign campaign={0};
    if (!save || !receive || !td_valid_id(id) || !document || strlen(document)>TD_SCENE_DRAFT_MAX
        || !td_dm_begin(&campaign,save,true)) {
        sqlite3_close(campaign.db);
        return td_fail(error,"Invalid expansion request or unavailable save.");
    }
    Expansion e={campaign.db,document,id,error};
    char *body=NULL;
    sqlite3_stmt *s=NULL;
    bool ok=td_dm_receipts(e.db) && td_execute(e.db,
        "CREATE TABLE IF NOT EXISTS scene_expansion(id TEXT PRIMARY KEY,request TEXT NOT NULL,"
        " location TEXT NOT NULL REFERENCES scene_map(location),original TEXT)",error)
        && valid(&e,"SELECT json_valid(?1)","Invalid expansion JSON.")
        && query(&e,&s,"SELECT request=json(?1),body FROM scene_expansion JOIN dm_receipt USING(id) WHERE id=?2");
    if (ok) {
        int rc=sqlite3_step(s);
        if (rc==SQLITE_ROW && sqlite3_column_int(s,0)) body=sqlite3_mprintf("%s",td_column_text(s,1));
        ok=body || rc==SQLITE_DONE || td_fail(error,"Conflicting expansion ID.");
    }
    sqlite3_finalize(s);
    ok=td_close_transaction(e.db,ok && (body || apply(&e,&body)),error);
    sqlite3_close(e.db);
    if (ok) receive(body);
    sqlite3_free(body);
    return ok;
}
