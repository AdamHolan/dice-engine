/* SQL NULL from json_type means the path is absent. A present null, false
 * and integer zero are distinct even when their extracted values look alike. */
static void match_field(const char *save, const OutputCheck *f, sqlite3_stmt *st)
{
    const char *type=(const char *)sqlite3_column_text(st,0);
    if (!type) type="missing";
    const char *value=(const char *)sqlite3_column_text(st,1);
    bool same_value=!f->value || (value && strlen(f->value)==(size_t)sqlite3_column_bytes(st,1)
                                  && !strcmp(value,f->value));
    if (!strcmp(type,f->type) && same_value) return;
    char *field=f->actor ? format("%s %s",f->actor,f->path) : strdup(f->path);
    char *expected=f->value ? format("%s %s",f->type,f->value) : strdup(f->type);
    /* Avoid dumping a full object or array on a type error. */
    if (strcmp(type,f->type))
        fail("%s: %s expected %s, got %s",save,field,expected,type);
    fail("%s: %s expected %s, got %s %.100s",save,field,expected,type,value);
}

static const char *field_query(const OutputCheck *f)
{
    if (!strcmp(f->type,"forbidden"))
        /* Search decoded keys and scalar values, including nested or escaped text. */
        return "SELECT 1 FROM json_tree(?1) WHERE instr(key,?2) OR instr(atom,?2)";
    if (f->actor)
        return "SELECT json_type(value,?2),json_extract(value,?2) FROM json_each(?1,'$.actors') "
               "WHERE json_type(?1,'$.actors')='array' AND json_extract(value,'$.id')=?3";
    if (!strcmp(f->type,"token"))
        return "SELECT CASE WHEN json_type(?1,?2)='text' AND "
               "instr(', '||json_extract(?1,?2)||', ', ', '||?3||', ') THEN 'token' ELSE 'missing token' END,?3";
    if (!strcmp(f->type,"cell") || !strcmp(f->type,"no cell"))
        return "SELECT CASE WHEN json_type(?1,?2)='array' THEN CASE WHEN EXISTS "
               "(SELECT 1 FROM json_each(?1,?2) WHERE type='array' AND value=?3) "
               "THEN 'cell' ELSE 'no cell' END END,?3";
    if (!strcmp(f->type,"length"))
        return "SELECT CASE WHEN json_type(?1,?2)='array' THEN 'length' ELSE json_type(?1,?2) END,"
               "json_array_length(?1,?2)";
    if (!strcmp(f->type,"members"))
        return "SELECT CASE WHEN json_type(?1,?2)='object' THEN 'members' ELSE json_type(?1,?2) END,"
               "count(*) FROM json_each(?1,?2)";
    return "SELECT json_type(?1,?2),json_extract(?1,?2)";
}

typedef struct { const char *path; char *json; } SavedField;

/* Compare typed paths. Object key order is incidental, array indices matter.
 * Counting both sides also catches repeated keys and empty containers. */
static void compare_tree(sqlite3 *db, const char *save, const char *path,
                         const char *expected, const char *actual)
{
    const char *sql=
        "WITH nodes AS (SELECT fullkey,type,atom,1 AS n FROM json_tree(?1) UNION ALL "
        "SELECT fullkey,type,atom,-1 FROM json_tree(?2)) "
        "SELECT fullkey FROM nodes GROUP BY fullkey,type,atom HAVING sum(n)<>0 LIMIT 1";
    sqlite3_stmt *st=NULL;
    CHECK(!sqlite3_prepare_v2(db,sql,-1,&st,NULL));
    CHECK(!sqlite3_bind_text(st,1,expected,-1,SQLITE_STATIC));
    CHECK(!sqlite3_bind_text(st,2,actual,-1,SQLITE_STATIC));
    int rc=sqlite3_step(st);
    if (rc==SQLITE_ROW)
        fail("%s: %s%s differs",save,path,(const char *)sqlite3_column_text(st,0)+1);
    CHECK(rc==SQLITE_DONE && !sqlite3_finalize(st));
}

static void check_tree(sqlite3 *db, const char *save, const OutputCheck *f,
                       sqlite3_stmt *st, SavedField *saved)
{
    const char *type=(const char *)sqlite3_column_text(st,0);
    if (!type || (strcmp(type,"array") && strcmp(type,"object")))
        fail("%s: %s expected array or object, got %s",save,f->path,type ? type : "missing");
    const char *value=(const char *)sqlite3_column_text(st,1);
    if (!strcmp(f->type,"integers")) {
        compare_tree(db,save,f->path,f->value,value);
    } else if (!strcmp(f->type,"remember")) {
        if (saved->json) fail("unmatched J_REMEMBER for %s",saved->path);
        saved->path=f->path;
        saved->json=strdup(value);
        CHECK(saved->json);
    } else {
        if (!saved->json || strcmp(f->path,saved->path)) fail("unmatched J_SAME for %s",f->path);
        compare_tree(db,save,f->path,saved->json,value);
        free(saved->json);
        *saved=(SavedField){0};
    }
}

static void check_output(const Command *c, const OutputCheck *checks, SavedField *saved)
{
    const char *save=basename(c->argv[2]);
    sqlite3 *db=NULL;
    for (const OutputCheck *f=checks; f->type; f++) {
        if (!strcmp(f->type,"contains")) {
            if (!strstr(c->out,f->value)) fail("%s: missing text '%s'",save,f->value);
            continue;
        }
        if (!db) {
            db=database(":memory:",SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
            sqlite3_stmt *valid=NULL;
            CHECK(!sqlite3_prepare_v2(db,"SELECT json_valid(?1) AND json_type(?1)='object'",-1,&valid,NULL));
            CHECK(!sqlite3_bind_text(valid,1,c->out,-1,SQLITE_STATIC));
            if (sqlite3_step(valid)!=SQLITE_ROW || !sqlite3_column_int(valid,0))
                fail("%s: expected a JSON object",save);
            CHECK(!sqlite3_finalize(valid));
        }
        bool forbidden=!strcmp(f->type,"forbidden");
        sqlite3_stmt *st=NULL;
        CHECK(!sqlite3_prepare_v2(db,field_query(f),-1,&st,NULL));
        CHECK(!sqlite3_bind_text(st,1,c->out,-1,SQLITE_STATIC));
        CHECK(!sqlite3_bind_text(st,2,forbidden ? f->value : f->path,-1,SQLITE_STATIC));
        if (sqlite3_bind_parameter_count(st)==3)
            CHECK(!sqlite3_bind_text(st,3,f->actor ? f->actor : f->value,-1,SQLITE_STATIC));
        int rc=sqlite3_step(st);
        if (forbidden) {
            if (rc==SQLITE_ROW) fail("%s: private marker '%s' in public receipt",save,f->value);
        } else {
            if (rc==SQLITE_DONE && f->actor) fail("%s: missing actor '%s'",save,f->actor);
            CHECK(rc==SQLITE_ROW);
            if (!strcmp(f->type,"integers") || !strcmp(f->type,"remember") || !strcmp(f->type,"same"))
                check_tree(db,save,f,st,saved);
            else match_field(save,f,st);
            rc=sqlite3_step(st);
            if (rc==SQLITE_ROW) fail("%s: duplicate actor '%s'",save,f->actor);
        }
        CHECK(rc==SQLITE_DONE && !sqlite3_finalize(st));
    }
    if (db) CHECK(!sqlite3_close(db));
}
