/* A family may vary the three policy blocks consumed by the importers below.
 * Build the world index once from the common document, with no policies. */
#define WITHOUT_POLICIES "json_remove(?1,'$.treedaleExpedition','$.treedaleWater','$.treedalePressure')"

static sqlite3 *import_template(const char *document)
{
    char *source=format("%s/import.json",folder);
    char *path=format("%s/import.sqlite",folder);
    sqlite3_stmt *q=NULL;
    TdError error={0};
    CHECK(td_prepare(initial,&q,"SELECT " WITHOUT_POLICIES,&error));
    td_bind_text(q,1,document);
    CHECK(sqlite3_step(q)==SQLITE_ROW && sqlite3_column_type(q,0)==SQLITE_TEXT);
    save(source,td_column_text(q,0),(size_t)sqlite3_column_bytes(q,0));
    CHECK(sqlite3_finalize(q)==SQLITE_OK);
    if (!td_campaign_init(path,source,&error)) fail("import template: %s",error.message);
    sqlite3 *file=database(path,SQLITE_OPEN_READONLY);
    sqlite3 *db=memory_copy(file);
    CHECK(sqlite3_close(file)==SQLITE_OK);
    free(source);
    free(path);
    return db;
}

static void check_import(sqlite3 **fixture,const Command *cmd)
{
    CHECK(cmd->argc==4 && !strcmp(cmd->argv[1],"init"));
    CHECK(access(cmd->argv[2],F_OK)!=0 && errno==ENOENT);
    Bytes doc=load(cmd->argv[3]);
    CHECK(doc.n && !memchr(doc.s,0,doc.n));
    if (!*fixture) *fixture=import_template(doc.s);
    sqlite3 *db=*fixture;
    TdError error={0};
    sqlite3_stmt *q=NULL;
    /* Compare decoded paths, types and values, including duplicate counts.
     * The source fixture and the edited JSON can spell Unicode differently. */
    execute(db,"BEGIN IMMEDIATE");
    CHECK(td_prepare(db,&q,
        "WITH nodes AS (SELECT fullkey,type,atom,1 delta FROM workshop,json_tree(document)"
        " UNION ALL SELECT fullkey,type,atom,-1 FROM json_tree(" WITHOUT_POLICIES "))"
        " UPDATE workshop SET document=?1 WHERE id=1 AND NOT EXISTS("
        " SELECT 1 FROM nodes GROUP BY fullkey,type,atom HAVING sum(delta)<>0)",&error));
    td_bind_text(q,1,doc.s);
    CHECK(sqlite3_step(q)==SQLITE_DONE);
    CHECK(sqlite3_finalize(q)==SQLITE_OK);
    if (sqlite3_changes(db)!=1) fail("import fixture changed outside policy blocks: %s",cmd->argv[3]);
    free(doc.s);

    bool ok=td_expedition_import(db,&error) && td_water_import(db,&error) && td_pressure_import(db,&error);
    if (ok != !cmd->expected) fail("unexpected import result for %s: %s",cmd->argv[2],error.message);
    if (!ok) {
        char *message=format("dice: %s\n",error.message);
        compare("import error",cmd->err_expected,message);
        free(message);
    }
    /* A valid retry must work on the very connection that rejected the input.
     * Discard successful rows too so the next case starts from the same world. */
    execute(db,"ROLLBACK");
    CHECK(sqlite3_get_autocommit(db) && !sqlite3_next_stmt(db,NULL));
}
#undef WITHOUT_POLICIES
