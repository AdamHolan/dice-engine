/* Only the test build of main.c redirects campaign lifetime. Cases opt in per
 * save. File, migration, catalog override, DM and restart tests bypass this. */
typedef struct Memory {
    char *path;
    TdCampaign game;
    struct Memory *next;
} Memory;

static Memory *games;
static sqlite3 *initial;
static unsigned memory_count;
static bool files_only;

static TdCampaign *lookup(const char *path)
{
    for (Memory *it=games;it;it=it->next)
        if (!strcmp(it->path,path)) return &it->game;
    return NULL;
}

TdCampaign *test_open(const char *path,TdError *error)
{
    TdCampaign *game=lookup(path);
    return game ? game : td_campaign_open(path,error);
}
void test_close(TdCampaign *game)
{
    for (Memory *it=games;it;it=it->next) if (game==&it->game) {
        CHECK(!game->catalog && sqlite3_get_autocommit(game->db));
        return;
    }
    td_campaign_close(game);
}
static sqlite3 *memory_copy(sqlite3 *source)
{
    sqlite3 *db=database(":memory:",SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
    sqlite3_backup *b=sqlite3_backup_init(db,"main",source,"main");
    CHECK(b && sqlite3_backup_step(b,-1)==SQLITE_DONE && sqlite3_backup_finish(b)==SQLITE_OK);
    CHECK(sqlite3_busy_timeout(db,5000)==SQLITE_OK);
    execute(db,"PRAGMA foreign_keys=ON");
    memory_count++;
    return db;
}
static void clone_memory(const char *path)
{
    CHECK(!lookup(path) && access(path,F_OK)!=0 && errno==ENOENT);
    Memory *m=calloc(1,sizeof *m);
    CHECK(m);
    m->path=strdup(path);
    m->next=games;
    games=m;
    m->game.db=memory_copy(initial);
}
static void clear_memory(void)
{
    while (games) {
        Memory *next=games->next;
        CHECK(!sqlite3_close(games->game.db));
        free(games->path);
        free(games);
        games=next;
    }
}
