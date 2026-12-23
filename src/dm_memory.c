#include "game_internal.h"

#include <string.h>

/* Immutable batches. The JSON document is both replay evidence and the only
   stored copy of the facts. Readers resolve revisions within their audience. */
static const char schema[] =
    "CREATE TABLE IF NOT EXISTS dm_memory("
    " seq INTEGER PRIMARY KEY,id TEXT UNIQUE NOT NULL,doc TEXT NOT NULL CHECK(json_valid(doc)),"
    " imported INTEGER NOT NULL,seconds INTEGER NOT NULL,position INTEGER NOT NULL,"
    " scene TEXT NOT NULL,revision INTEGER NOT NULL);"
    "CREATE TABLE IF NOT EXISTS dm_recovery("
    " source TEXT PRIMARY KEY REFERENCES game_event(id),pickup TEXT UNIQUE NOT NULL"
    " REFERENCES game_event(id) DEFERRABLE INITIALLY DEFERRED);"
    "CREATE VIEW IF NOT EXISTS dm_fact AS SELECT m.seq,m.id,"
    " coalesce((SELECT g.details->>'$.seconds' FROM game_event g"
    " WHERE m.imported AND g.id=f.value->>'$.event'),m.seconds) seconds,"
    " m.position,m.scene,m.revision,"
    " f.value AS fact,f.value->>'$.key' AS key,f.value->>'$.kind' AS kind,"
    " f.value->>'$.event' AS event,f.value->'$.value' AS content"
    " FROM dm_memory m,json_each(m.doc,'$.facts') f;";

static bool exists(sqlite3 *db, const char *table, bool *present)
{
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, "SELECT 1 FROM sqlite_schema WHERE type='table' AND name=?1", NULL)) return false;
    td_bind_text(s, 1, table);
    int rc = sqlite3_step(s);
    *present = rc == SQLITE_ROW;
    sqlite3_finalize(s);
    return rc == SQLITE_DONE || *present;
}

static bool audience_id(const char *id)
{
    return id && (!strcmp(id, "player") || !strcmp(id, "gm")
        || (!strncmp(id, "npc:", 4) && td_valid_id(id + 4)));
}

/* Validate against the exact receipt, not a prose claim or a requested
   quantity which remove-item may have clamped. Only ordinary, single items. */
static bool valid_drop(sqlite3 *db, const char *fact, bool importing)
{
    sqlite3_stmt *s = NULL;
    const char *sql =
        "SELECT 1 FROM game_event g JOIN play_state p ON g.actor_id=p.actor_id"
        " JOIN scene_map m ON m.id=?1->>'$.scene' AND m.revision=?1->>'$.revision'"
        " JOIN opened_scene o ON o.location=m.location"
        " JOIN scene_area a ON a.location=m.location AND a.id=?1->>'$.area'"
        " WHERE g.id=?1->>'$.event' AND g.action='remove-item'"
        " AND ?1->'$.audience'=json_array('player') AND coalesce(?1->>'$.visit',0)=0"
        " AND json_type(?1,'$.value.item')='text' AND length(?1->>'$.value.item') BETWEEN 1 AND 127"
        " AND json_type(?1,'$.value.where')='text' AND json_type(?1,'$.value.recoverable')='true'"
        " AND CASE WHEN json_type(g.details,'$.removedItem') IS NULL THEN"
        " ?2 AND g.message='You give up 1 x '||(?1->>'$.value.item')||'.'"
        " ELSE g.details->>'$.removedItem.quantity'=1 AND g.details->>'$.removedItem.ordinary'=1"
        " AND g.details->>'$.removedItem.item'=?1->>'$.value.item'"
        " AND g.details->>'$.removedItem.scene'=m.id AND g.details->>'$.removedItem.revision'=m.revision"
        " AND g.details->>'$.removedItem.area'=a.id END"
        " AND NOT EXISTS(SELECT 1 FROM dm_fact WHERE kind='drop' AND event=g.id)"
        " AND NOT EXISTS(SELECT 1 FROM inventory WHERE name=?1->>'$.value.item' COLLATE NOCASE)"
        " AND NOT EXISTS(SELECT 1 FROM game_event later WHERE later.sequence>g.sequence"
        " AND later.action='grant-item' AND substr(later.target||'|',1,length(?1->>'$.value.item')+1)"
        " =(?1->>'$.value.item')||'|' COLLATE NOCASE)";
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, fact);
    sqlite3_bind_int(s, 2, importing);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    sqlite3_finalize(s);
    return ok;
}

static bool validate_fact(sqlite3 *db, const char *fact, const TdGameView *view, bool importing)
{
    static const char sql[] =
        "SELECT ?1->>'$.key',?1->>'$.kind',?1->>'$.replaces',old.id,old.kind,"
        " json_type(?1,'$.value')"
        " FROM play_state p LEFT JOIN dm_fact old ON old.seq="
        " (SELECT max(seq) FROM dm_fact WHERE key=?1->>'$.key') AND old.key=?1->>'$.key'"
        " WHERE json_type(?1,'$.key')='text' AND json_type(?1,'$.kind')='text'"
        " AND json_type(?1,'$.audience')='array' AND json_array_length(?1,'$.audience') BETWEEN 1 AND 32"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1) WHERE key NOT IN"
        " ('key','kind','value','audience','replaces','event','check','success','summary','visit','scene','revision','area'))"
        " AND (?1->>'$.kind'='drop' OR (json_type(?1,'$.scene') IS NULL"
        " AND json_type(?1,'$.area') IS NULL AND json_type(?1,'$.revision') IS NULL))"
        " AND (json_type(?1,'$.summary') IS NULL OR json_type(?1,'$.summary')='text')"
        " AND (json_type(?1,'$.visit') IS NULL OR json_type(?1,'$.visit') IN ('true','false'))"
        " AND (json_type(?1,'$.replaces') IS NULL OR json_type(?1,'$.replaces')='text')"
        " AND (json_type(?1,'$.event') IS NULL OR EXISTS(SELECT 1 FROM game_event"
        " WHERE id=?1->>'$.event' AND actor_id=p.actor_id AND details->>'$.seconds'<=p.seconds))"
        " AND ((json_type(?1,'$.check') IS NULL AND json_type(?1,'$.success') IS NULL)"
        " OR (json_type(?1,'$.success') IN ('true','false') AND EXISTS(SELECT 1 FROM check_event"
        " WHERE id=?1->>'$.check' AND actor_id=p.actor_id AND success=?1->>'$.success')))";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, fact);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    if (ok) {
        const char *key = td_column_text(s, 0), *kind = td_column_text(s, 1);
        const char *prior = td_column_text(s, 2), *old = td_column_text(s, 3);
        const char *type = td_column_text(s, 5);
        ok = td_valid_id(key) && type && ((!old && !prior)
            || (old && prior && !strcmp(old, prior) && !strcmp(kind, td_column_text(s, 4))));
        if (ok && !strcmp(kind, "drop")) ok = !old && valid_drop(db, fact, importing);
        else if (ok && !strcmp(kind, "hands")) ok = !strcmp(key, "hands") && !strcmp(type, "text");
        else if (ok && !strcmp(kind, "pendingRoll"))
            ok = !strcmp(key, "pendingRoll") && (!strcmp(type, "true") || !strcmp(type, "false"));
        else if (ok && !strcmp(kind, "observation")) ok = view->has_scene;
        else if (ok) ok = !strcmp(kind, "knowledge");
    }
    sqlite3_finalize(s);
    if (!ok || !td_prepare(db, &s, "SELECT value,type FROM json_each(?1,'$.audience')", NULL)) return false;
    td_bind_text(s, 1, fact);
    int rc;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
        if (strcmp(td_column_text(s, 1), "text") || !audience_id(td_column_text(s, 0))) ok = false;
    }
    sqlite3_finalize(s);
    return ok && rc == SQLITE_DONE;
}

/* The importer accepts reviewed evidence, never prose or an unguarded
   snapshot. A supplied invariant must be understood and match exactly. */
static bool matches(sqlite3 *db, const char *doc, const TdGameView *view)
{
    static const char sql[] =
        "WITH expected AS (SELECT ?1->'$.match' j)"
        " SELECT 1 FROM expected,play_state p JOIN actor a ON a.id=p.actor_id"
        " WHERE json_type(j)='object' AND NOT EXISTS(SELECT 1 FROM json_each(j) WHERE key NOT IN"
        " ('actor','name','seconds','location','scene','revision','area','event','check','success',"
        " 'removed','hp','cp','inventory'))"
        " AND p.actor_id=j->>'$.actor' AND a.name=j->>'$.name' AND p.seconds=j->>'$.seconds'"
        " AND p.location_id=j->>'$.location' AND ?2 IS j->>'$.scene' AND ?3=j->>'$.revision'"
        " AND (?4 IS j->>'$.area' OR json_type(j,'$.area') IS NULL)"
        " AND (SELECT id FROM game_event ORDER BY sequence DESC LIMIT 1)=j->>'$.event'"
        " AND (SELECT id FROM check_event ORDER BY sequence DESC LIMIT 1) IS j->>'$.check'"
        " AND (SELECT success FROM check_event ORDER BY sequence DESC LIMIT 1) IS j->>'$.success'"
        " AND NOT EXISTS(SELECT 1 FROM inventory WHERE name=j->>'$.removed' COLLATE NOCASE)"
        " AND (json_type(j,'$.hp') IS NULL OR p.hp=j->>'$.hp')"
        " AND (json_type(j,'$.cp') IS NULL OR p.copper=j->>'$.cp')"
        " AND (json_type(j,'$.inventory') IS NULL OR json_type(j,'$.inventory')='object')"
        " AND NOT EXISTS(SELECT 1 FROM json_each(j,'$.inventory') i WHERE i.type<>'integer' OR"
        " i.value<>coalesce((SELECT sum(quantity) FROM inventory WHERE name=i.key COLLATE NOCASE),0))";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, doc);
    td_bind_text(s, 2, view->has_scene ? view->scene_id : NULL);
    sqlite3_bind_int(s, 3, view->scene_revision);
    td_bind_text(s, 4, view->scene_area);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    sqlite3_finalize(s);
    return ok;
}

static bool validate(sqlite3 *db, const char *doc, bool importing, const TdGameView *view)
{
    /* Reject duplicate JSON fields, repeated fact keys and duplicate claims
       against one removal, even when both are in this same request. */
    const char *sql =
        "SELECT value FROM json_each(?1,'$.facts') WHERE json_type(?1,'$.facts')='array'"
        " AND json_array_length(?1,'$.facts') BETWEEN 1 AND 32"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.facts') WHERE type<>'object')"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1) WHERE key NOT IN ('facts','match'))"
        " AND NOT EXISTS(SELECT 1 FROM json_tree(?1) GROUP BY parent,key HAVING count(*)>1)"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.facts') GROUP BY value->>'$.key' HAVING count(*)>1)"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.facts') WHERE value->>'$.kind'='drop'"
        " GROUP BY value->>'$.event' HAVING count(*)>1)"
        " AND (json_type(?1,'$.match') IS NOT NULL)=?2";
    if (strstr(doc, "\\u0000")) return false;
    if (importing && !matches(db, doc, view)) return false;
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, doc);
    sqlite3_bind_int(s, 2, importing);
    int rc, n = 0;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
        const char *fact = td_column_text(s, 0);
        if (!fact || *fact != '{' || !validate_fact(db, fact, view, importing)) break;
        ++n;
    }
    sqlite3_finalize(s);
    return n && rc == SQLITE_DONE;
}

static bool append_memory(sqlite3 *db, const TdGameView *view, const char *id, const char *doc,
                          bool importing, const char *action, char **body)
{
    sqlite3_stmt *s = NULL;
    const char *insert =
        "INSERT INTO dm_memory(id,doc,imported,seconds,position,scene,revision)"
        " SELECT ?1,json(?2),?3,?4,(SELECT max(sequence) FROM game_event),?5,?6"
        " WHERE NOT EXISTS(SELECT 1 FROM game_event WHERE id=?1)"
        " AND NOT EXISTS(SELECT 1 FROM check_event WHERE id=?1)"
        " AND (?3=0 OR NOT EXISTS(SELECT 1 FROM dm_memory))";
    if (!td_prepare(db, &s, insert, NULL)) return false;
    td_bind_text(s, 1, id);
    td_bind_text(s, 2, doc);
    sqlite3_bind_int(s, 3, importing);
    sqlite3_bind_int(s, 4, view->seconds);
    td_bind_text(s, 5, view->scene_id);
    sqlite3_bind_int(s, 6, view->scene_revision);
    bool ok = td_step_done(db, s, NULL) && sqlite3_changes(db) == 1;
    sqlite3_finalize(s);
    if (!ok) return false;
    *body = sqlite3_mprintf("{\"id\":\"%s\",\"action\":\"%s\",\"elapsed\":0}", id,
                            action);
    return *body && td_dm_store(db, id, *body);
}

static bool record(TdCampaign *campaign, const char *id, const char *doc, bool importing, char **body)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *s = NULL;
    const char *lookup =
        "SELECT r.body,m.imported=?3 AND m.doc=json(?2) AND m.doc->'$.facts[0].evidence' IS NULL FROM dm_receipt r"
        " LEFT JOIN dm_memory m USING(id) WHERE r.id=?1";
    if (!td_prepare(db, &s, lookup, NULL)) return false;
    td_bind_text(s, 1, id);
    td_bind_text(s, 2, doc);
    sqlite3_bind_int(s, 3, importing);
    int rc = sqlite3_step(s);
    if (rc == SQLITE_ROW && sqlite3_column_int(s, 1))
        *body = sqlite3_mprintf("%s", td_column_text(s, 0));
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE) return *body != NULL;

    TdGameView view;
    TdError err = {0};
    if (!td_load_game_view(campaign, &view, &err) || !validate(db, doc, importing, &view)) return false;
    return append_memory(db, &view, id, doc, importing, importing ? "import" : "remember", body);
}

// Evidence is generated only by the engine. Manual continuity documents cannot
// supply the evidence field. Resolve retries before consulting the current board.
bool td_dm_evidence_begin(sqlite3 *db, const char *id, const char *action, const char *observer,
                          const char *selection, char **body)
{
    sqlite3_stmt *s = NULL;
    if (!td_dm_receipts(db) || !td_execute(db, schema, NULL)
        || !td_prepare(db, &s, "SELECT r.body,r.body->>'$.action'=?2 AND "
            "m.doc->>'$.facts[0].evidence.observer'=?3 AND m.doc->>'$.facts[0].evidence.selection'=?4"
            " FROM dm_receipt r LEFT JOIN dm_memory m USING(id) WHERE r.id=?1", NULL)) return false;
    td_bind_text(s, 1, id);
    td_bind_text(s, 2, action);
    td_bind_text(s, 3, observer);
    td_bind_text(s, 4, selection);
    int rc = sqlite3_step(s);
    if (rc == SQLITE_ROW && sqlite3_column_int(s, 1)) *body = sqlite3_mprintf("%s", td_column_text(s, 0));
    sqlite3_finalize(s);
    return rc == SQLITE_DONE || *body;
}

bool td_dm_evidence_store(TdCampaign *campaign, const char *id, const char *action, const char *doc, char **body)
{
    TdGameView view;
    TdError err = {0};
    sqlite3_stmt *s = NULL;
    if (!td_prepare(campaign->db, &s, "SELECT 1 FROM dm_fact WHERE key=?1 LIMIT 1", NULL)) return false;
    td_bind_text(s, 1, id);
    bool fresh = sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    return fresh && td_load_game_view(campaign, &view, &err)
        && append_memory(campaign->db, &view, id, doc, false, action, body);
}

bool td_dm_remember(const char *save, const char *id, const char *document, bool importing,
                    void (*receive)(const char *), TdError *error)
{
    TdCampaign campaign = {0};
    char *body = NULL;
    bool ok = save && td_valid_id(id) && document && strlen(document) <= 32768 && receive
        && td_dm_begin(&campaign, save, true);
    if (ok) {
        ok = td_dm_receipts(campaign.db) && td_execute(campaign.db, schema, NULL)
            && record(&campaign, id, document, importing, &body);
        ok = td_close_transaction(campaign.db, ok, NULL);
    }
    sqlite3_close(campaign.db);
    if (ok) receive(body);
    sqlite3_free(body);
    return ok || td_fail(error, "Continuity conflict. Review document, evidence, audience, previous revision and request ID.");
}

/* Resolve what each observer last learned before applying locality filters.
   Leaving a scene must not resurrect an earlier revision of a fact. */
#define KNOWN "WITH known AS (SELECT *,row_number() OVER(PARTITION BY key ORDER BY seq DESC) AS rank" \
    " FROM dm_fact f WHERE ?1='gm' OR EXISTS(SELECT 1 FROM json_each(f.fact,'$.audience') WHERE value=?1))," \
    " current AS (SELECT * FROM known k WHERE rank=1 AND content<>'null'" \
    " AND NOT EXISTS(SELECT 1 FROM dm_recovery WHERE source=k.event AND k.kind='drop')" \
    " AND (coalesce(fact->>'$.visit',0)=0 OR NOT EXISTS(SELECT 1 FROM game_event" \
    " WHERE sequence>k.position AND action IN ('move','approach','withdraw','step','step-careful','fight')))) "

bool td_dm_allows_fixture(sqlite3 *db)
{
    bool present;
    return exists(db, "dm_memory", &present) && !present;
}

bool td_dm_memory(sqlite3 *db, const TdGameView *view, char **facts)
{
    bool present;
    if (!exists(db, "dm_memory", &present)) return false;
    if (!present) return true;
    const char *sql = KNOWN
        "SELECT json_object('hands',(SELECT fact->>'$.value' FROM current WHERE kind='hands'),"
        " 'pendingRoll',json((SELECT content FROM current WHERE kind='pendingRoll')),"
        " 'observations',json((SELECT json_group_object(key,json(content)) FROM current k"
        " WHERE (kind='observation' AND scene=?2 AND revision=?3)"
        " OR (kind='sighting' AND content->>'$.discovery' IS NOT NULL AND scene=?2 AND revision=?3)"
        " OR (kind='report' AND content->>'$.reported.discovery' IS NOT NULL AND EXISTS"
        " (SELECT 1 FROM dm_fact src WHERE src.id=k.fact->>'$.evidence.selection'"
        " AND src.scene=?2 AND src.revision=?3)))),"
        " 'knowledge',json((SELECT json_group_object(key,json(content)) FROM current"
        " WHERE kind IN ('knowledge','drop'))),"
        " 'lastSight',json((SELECT content FROM current WHERE kind IN ('sighting','report')"
        " AND coalesce(content->>'$.discovery',content->>'$.reported.discovery') IS NULL"
        " AND ((?4 AND position >= (SELECT max(sequence) FROM game_event WHERE action='fight'))"
        " OR (NOT ?4 AND scene=?2 AND revision=?3 AND position >= coalesce((SELECT max(sequence)"
        " FROM game_event WHERE action IN ('fight','withdraw','move','enter-vessel','exit-vessel')),0)"
        " AND coalesce(content->>'$.area',content->>'$.reported.area') IS NOT NULL))"
        " ORDER BY seq DESC LIMIT 1))) WHERE EXISTS(SELECT 1 FROM known)";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, "player");
    td_bind_text(s, 2, view->scene_id);
    sqlite3_bind_int(s, 3, view->scene_revision);
    sqlite3_bind_int(s, 4, view->in_combat);
    int rc = sqlite3_step(s);
    if (rc == SQLITE_ROW && sqlite3_column_text(s, 0))
        *facts = sqlite3_mprintf("%s", td_column_text(s, 0));
    sqlite3_finalize(s);
    return rc == SQLITE_DONE || *facts != NULL;
}

/* The public journal includes DM actions and the versions known at the time.
   NPCs receive only their own knowledge. GM provenance is opt-in. */
bool td_dm_history(const char *save, const char *audience, bool journal,
                   void (*receive)(const char *), TdError *error)
{
    TdCampaign campaign = {0};
    bool memory = false, receipts = false;
    bool ok = save && receive && audience_id(audience) && td_dm_begin(&campaign, save, false)
        && exists(campaign.db, "dm_memory", &memory) && exists(campaign.db, "dm_receipt", &receipts);
    const char *sql = "SELECT json('[]')";
    if (journal && receipts && (!strcmp(audience, "player") || !strcmp(audience, "gm")))
        sql = "SELECT json_group_array(json(body)) FROM (SELECT body FROM dm_receipt ORDER BY rowid)";
    if (memory && !journal)
        sql = KNOWN "SELECT json_group_array(json(entry)) FROM (SELECT CASE WHEN ?1='gm'"
            " THEN json_object('id',id,'seconds',seconds,'fact',json(fact))"
            " ELSE json_object('key',key,'value',json(content),'seconds',seconds) END entry"
            " FROM current ORDER BY seq,key)";
    if (memory && journal)
        sql = "SELECT json_group_array(json(entry)) FROM ("
            " SELECT r.rowid n,0 t,'' k,r.body entry FROM dm_receipt r WHERE ?1 IN ('player','gm')"
            " AND (r.body->>'$.action'='investigate' OR NOT EXISTS(SELECT 1 FROM dm_memory WHERE id=r.id))"
            " UNION ALL SELECT r.rowid,f.seconds,f.key,CASE WHEN ?1='gm' THEN"
            " json_object('id',f.id,'seconds',f.seconds,'fact',json(f.fact)) ELSE"
            " json_object('seconds',f.seconds,'key',f.key,'value',json(f.content),'summary',f.fact->>'$.summary') END"
            " FROM dm_receipt r JOIN dm_fact f USING(id) WHERE ?1='gm'"
            " OR EXISTS(SELECT 1 FROM json_each(f.fact,'$.audience') WHERE value=?1) ORDER BY 1,2,3)";
    char *out = NULL;
    sqlite3_stmt *s = NULL;
    if (ok && td_prepare(campaign.db, &s, sql, NULL)) {
        if (sqlite3_bind_parameter_count(s)) td_bind_text(s, 1, audience);
        if (sqlite3_step(s) == SQLITE_ROW && sqlite3_column_text(s, 0))
            out = sqlite3_mprintf("%s", td_column_text(s, 0));
    }
    sqlite3_finalize(s);
    sqlite3_close(campaign.db);
    if (!out) return td_fail(error, "Cannot read continuity.");
    receive(out);
    sqlite3_free(out);
    return true;
}

/* Narrow bridge for reviewed historical single-item removals. The receipt
   source is unique even if a caller retries with a different pickup ID. */
bool td_dm_recover(sqlite3 *db, const TdPlayState *state, const TdGameCommand *cmd, TdError *error)
{
    const char *sql = KNOWN
        "SELECT event,fact->>'$.value.item',g.details->>'$.removedItem.packWeight'"
        " FROM current f JOIN game_event g ON g.id=f.event JOIN scene_map m"
        " ON m.location=?2 AND m.id=f.fact->>'$.scene' AND m.revision=f.fact->>'$.revision'"
        " AND m.current_area=f.fact->>'$.area' WHERE f.key=?3 AND f.kind='drop'"
        " AND NOT EXISTS(SELECT 1 FROM inventory WHERE name=f.fact->>'$.value.item' COLLATE NOCASE)"
        " AND NOT EXISTS(SELECT 1 FROM game_event g WHERE g.sequence>f.position AND g.action='grant-item'"
        " AND substr(g.target||'|',1,length(f.fact->>'$.value.item')+1)=(f.fact->>'$.value.item')||'|' COLLATE NOCASE)";
    sqlite3_stmt *s = NULL;
    bool ok = td_prepare(db, &s, sql, NULL);
    if (ok) {
        td_bind_text(s, 1, "player");
        td_bind_text(s, 2, state->location_id);
        td_bind_text(s, 3, cmd->target);
        ok = sqlite3_step(s) == SQLITE_ROW;
    }
    sqlite3_stmt *claim = NULL;
    if (ok) ok = td_prepare(db, &claim, "INSERT INTO dm_recovery VALUES(?1,?2)", NULL);
    if (ok) {
        td_bind_text(claim, 1, td_column_text(s, 0));
        td_bind_text(claim, 2, cmd->id);
        TdInventoryItem recovered = {.quantity = 1, .pack_weight_lb = sqlite3_column_double(s, 2)};
        const char *name = td_column_text(s, 1);
        ok = name && strlen(name) < sizeof recovered.name && td_step_done(db, claim, NULL);
        if (ok) {
            strcpy(recovered.name, name);
            ok = td_inventory_add(db, &recovered, error);
        }
    }
    sqlite3_finalize(claim);
    sqlite3_finalize(s);
    return ok || td_fail(error, "No recoverable item here.");
}

/* The event and its optional private sighting share an ID and transaction.
   A repeated investigation may cost time but cannot duplicate evidence. */
bool td_discovery_record(sqlite3 *db, const char *id, TdError *error)
{
    sqlite3_stmt *s=NULL;
    if (!td_execute(db,schema,error) || !td_prepare(db,&s,
        "SELECT 1 FROM dm_fact WHERE key=?1 OR id=?1 UNION ALL SELECT 1 FROM check_event WHERE id=?1",error))
        return false;
    td_bind_text(s,1,id);
    int rc=sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc!=SQLITE_DONE) return td_fail(error,"Investigation ID already used.");
    const char *sql=
        "WITH attempt AS (SELECT sequence,substr(target,1,instr(target,' ')-1) observer,"
        " substr(target,instr(target,' ')+6) prop,details->>'$.explorationTotal' score"
        " FROM game_event WHERE id=?1 AND action='investigate')"
        " INSERT INTO dm_memory(id,doc,imported,seconds,position,scene,revision)"
        " SELECT ?1,json_object('facts',json_array(json_object('key',?1,'event',?1,'kind','sighting',"
        " 'audience',json_array(t.observer),'value',json_object('seenAt',p.seconds,'place',w.title,"
        " 'area',a.area,'object',o.name,'discovery',d.value->>'$.detail'),"
        " 'evidence',json_object('observer',t.observer,'subject','prop:'||t.prop,'total',t.score,"
        " 'dc',d.value->>'$.dc','scene',m.id,'revision',m.revision)))),0,p.seconds,t.sequence,m.id,m.revision"
        " FROM attempt t CROSS JOIN play_state p JOIN scene_map m ON m.location=p.location_id"
        " JOIN world_record w ON w.id=m.location JOIN scene_placement a ON a.location=m.location AND a.prop=t.prop"
        " JOIN scene_prop o ON o.location=m.location AND o.id=t.prop"
        " JOIN json_each(m.draft,'$.layout.discoveries') d ON d.value->>'$.object'=t.prop"
        " WHERE t.score>=d.value->>'$.dc' AND NOT EXISTS(SELECT 1 FROM dm_fact f"
        " WHERE f.kind='sighting' AND f.scene=m.id AND f.revision=m.revision"
        " AND f.fact->>'$.evidence.observer'=t.observer AND f.fact->>'$.evidence.subject'='prop:'||t.prop"
        " AND f.content->>'$.discovery' IS NOT NULL)";
    if (!td_prepare(db,&s,sql,error)) return false;
    td_bind_text(s,1,id);
    bool ok=td_step_done(db,s,error);
    sqlite3_finalize(s);
    return ok;
}
