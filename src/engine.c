#define _POSIX_C_SOURCE 200809L
#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <sqlite3.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { APPLICATION_ID = 0x5452444c, MAX_WORKSHOP_BYTES = 64 * 1024 * 1024 };

static const struct {
    const char *name;
    TdAbility ability;
} skills[TD_SKILL_COUNT] = {
    {"acrobatics", TD_DEX}, {"animal-handling", TD_WIS}, {"arcana", TD_INT},
    {"athletics", TD_STR}, {"deception", TD_CHA}, {"history", TD_INT},
    {"insight", TD_WIS}, {"intimidation", TD_CHA}, {"investigation", TD_INT},
    {"medicine", TD_WIS}, {"nature", TD_INT}, {"perception", TD_WIS},
    {"performance", TD_CHA}, {"persuasion", TD_CHA}, {"religion", TD_INT},
    {"sleight-of-hand", TD_DEX}, {"stealth", TD_DEX}, {"survival", TD_WIS},
};

bool td_fail(TdError *error, const char *format, ...)
{
    if (error) {
        va_list args;
        va_start(args, format);
        vsnprintf(error->message, sizeof error->message, format, args);
        va_end(args);
    }
    return false;
}

bool td_execute(sqlite3 *db, const char *sql, TdError *error)
{
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK
        || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
}

bool td_prepare(sqlite3 *db, sqlite3_stmt **statement, const char *sql, TdError *error)
{
    return sqlite3_prepare_v2(db, sql, -1, statement, NULL) == SQLITE_OK
        || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
}

bool td_step_done(sqlite3 *db, sqlite3_stmt *statement, TdError *error)
{
    return sqlite3_step(statement) == SQLITE_DONE
        || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
}

void td_bind_text(sqlite3_stmt *statement, int index, const char *value)
{
    sqlite3_bind_text(statement, index, value, -1, SQLITE_STATIC);
}

const char *td_column_text(sqlite3_stmt *statement, int index)
{
    return (const char *)sqlite3_column_text(statement, index);
}

static bool read_integer(sqlite3 *db, const char *sql, int *result, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    bool ok = sqlite3_step(statement) == SQLITE_ROW;
    if (ok) *result = sqlite3_column_int(statement, 0);
    else td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static sqlite3 *open_database(const char *path, bool create, TdError *error)
{
    if (create) {
        int file = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (file >= 0) {
            close(file);
        } else if (errno != EEXIST) {
            td_fail(error, "Unable to create '%s': %s", path, strerror(errno));
            return NULL;
        }
    }
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        td_fail(error, "Unable to open '%s': %s", path, db ? sqlite3_errmsg(db) : "out of memory");
        sqlite3_close(db);
        return NULL;
    }
    sqlite3_busy_timeout(db, 5000);
    if (!td_execute(db, "PRAGMA foreign_keys = ON", error)) {
        sqlite3_close(db);
        return NULL;
    }
    return db;
}

bool td_close_transaction(sqlite3 *db, bool ok, TdError *error)
{
    if (ok && td_execute(db, "COMMIT", error)) return true;
    td_execute(db, "ROLLBACK", NULL);
    return false;
}

static const char schema[] =
    "PRAGMA application_id = 0x5452444c;"
    "PRAGMA user_version = 1;"
    "CREATE TABLE workshop ("
    " id INTEGER PRIMARY KEY CHECK(id=1), document TEXT NOT NULL CHECK(json_valid(document))"
    ");"
    "CREATE TABLE world_record ("
    " id TEXT PRIMARY KEY, kind TEXT NOT NULL, title TEXT NOT NULL,"
    " gm_only INTEGER NOT NULL CHECK(gm_only IN (0,1)), body TEXT NOT NULL CHECK(json_valid(body))"
    ");"
    "CREATE TABLE actor ("
    " id TEXT PRIMARY KEY, name TEXT NOT NULL, level INTEGER NOT NULL CHECK(level BETWEEN 1 AND 20),"
    " str INTEGER NOT NULL CHECK(str BETWEEN 1 AND 30), dex INTEGER NOT NULL CHECK(dex BETWEEN 1 AND 30),"
    " con INTEGER NOT NULL CHECK(con BETWEEN 1 AND 30), intel INTEGER NOT NULL CHECK(intel BETWEEN 1 AND 30),"
    " wis INTEGER NOT NULL CHECK(wis BETWEEN 1 AND 30), cha INTEGER NOT NULL CHECK(cha BETWEEN 1 AND 30),"
    " skills INTEGER NOT NULL CHECK(skills BETWEEN 0 AND 262143)"
    ");"
    "CREATE TABLE check_event ("
    " sequence INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE, actor_id TEXT NOT NULL REFERENCES actor(id),"
    " skill INTEGER NOT NULL CHECK(skill BETWEEN 0 AND 17), dc INTEGER NOT NULL CHECK(dc BETWEEN 1 AND 99),"
    " passive INTEGER NOT NULL CHECK(passive IN (0,1)), edge INTEGER NOT NULL CHECK(edge BETWEEN 0 AND 2),"
    " manual_first INTEGER NOT NULL, manual_second INTEGER NOT NULL, modifier INTEGER NOT NULL,"
    " first INTEGER NOT NULL, second INTEGER NOT NULL, kept INTEGER NOT NULL, total INTEGER NOT NULL,"
    " success INTEGER NOT NULL CHECK(success IN (0,1)), created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
    ");";

static char *read_workshop(const char *path, TdError *error)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        td_fail(error, "Unable to read workshop '%s'.", path);
        return NULL;
    }
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    char *text = NULL;
    if (size > 0 && size <= MAX_WORKSHOP_BYTES && fseek(file, 0, SEEK_SET) == 0) {
        text = malloc((size_t)size + 1);
        if (text && fread(text, 1, (size_t)size, file) == (size_t)size
            && !memchr(text, '\0', (size_t)size)) {
            text[size] = '\0';
            fclose(file);
            return text;
        }
    }
    free(text);
    fclose(file);
    td_fail(error, "Unable to read a non-empty JSON workshop under 64 MiB from '%s'.", path);
    return NULL;
}

static bool valid_workshop(sqlite3 *db, const char *text, TdError *error)
{
    const char *sql =
        "SELECT CASE WHEN json_valid(?1) THEN COALESCE("
        " json_extract(?1,'$.kind')='odm.workshop'"
        " AND json_type(?1,'$.version')='integer' AND json_extract(?1,'$.version')=1"
        " AND json_type(?1,'$.manifest.name')='text'"
        " AND length(trim(json_extract(?1,'$.manifest.name')))>0,0) ELSE 0 END";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, text);
    bool ok = sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == 1;
    sqlite3_finalize(statement);
    return ok || td_fail(error, "Expected an OGM workshop bundle with a name and format version 1.");
}

static const struct {
    const char *path;
    const char *kind;
    const char *title;
    bool gm_only;
} world_kinds[] = {
    {"$.lore", "lore", "$.title", false}, {"$.locations", "location", "$.name", false},
    {"$.npcs", "npc", "$.name", false}, {"$.factions", "faction", "$.name", true},
    {"$.encounters", "encounter", "$.name", true}, {"$.tables", "table", "$.name", true},
    {"$.maps", "map", "$.name", true}, {"$.storyboard", "storyboard", "$.title", true},
    {"$.monsters", "monster", "$.name", true}, {"$.homebrew", "homebrew", "$.name", true},
    {"$.pregens", "pregen", "$.name", true}, {"$.shops", "shop", "$.name", true},
};

static bool index_workshop(sqlite3 *db, TdError *error)
{
    const char *validate =
        "SELECT COALESCE(json_type(document,?1),'array')='array' AND NOT EXISTS("
        " SELECT 1 FROM json_each(document,?1) AS entry WHERE CASE"
        " WHEN entry.type!='object' THEN 1"
        " WHEN COALESCE(length(trim(entry.value ->> ?2)),0)=0"
        " OR COALESCE(json_type(entry.value,?2),'')!='text' THEN 1"
        " WHEN ?3='lore' AND COALESCE(entry.value ->> '$.visibility','party')"
        " NOT IN ('party','dm') THEN 1 ELSE 0 END) FROM workshop";
    const char *insert =
        "INSERT INTO world_record(id,kind,title,gm_only,body)"
        " SELECT ?2 || '/' || CASE WHEN typeof(entry.value ->> '$.ref')='text'"
        " AND length(trim(entry.value ->> '$.ref'))>0 THEN 'ref/' || (entry.value ->> '$.ref')"
        " ELSE 'index/' || entry.key END, ?2, entry.value ->> ?3,"
        " (?4 OR COALESCE(entry.value ->> '$.visibility'='dm',0)"
        " OR COALESCE(json_type(entry.value,'$.secret')='true',0)), entry.value"
        " FROM workshop, json_each(document,?1) AS entry";
    sqlite3_stmt *validation = NULL, *insertion = NULL;
    bool ok = td_prepare(db, &validation, validate, error) && td_prepare(db, &insertion, insert, error);
    for (size_t i = 0; ok && i < sizeof world_kinds / sizeof world_kinds[0]; ++i) {
        td_bind_text(validation, 1, world_kinds[i].path);
        td_bind_text(validation, 2, world_kinds[i].title);
        td_bind_text(validation, 3, world_kinds[i].kind);
        if (sqlite3_step(validation) != SQLITE_ROW || !sqlite3_column_int(validation, 0)) {
            ok = td_fail(error, "Invalid entries in workshop field '%s'.", world_kinds[i].path + 2);
            break;
        }
        sqlite3_reset(validation);
        td_bind_text(insertion, 1, world_kinds[i].path);
        td_bind_text(insertion, 2, world_kinds[i].kind);
        td_bind_text(insertion, 3, world_kinds[i].title);
        sqlite3_bind_int(insertion, 4, world_kinds[i].gm_only);
        ok = td_step_done(db, insertion, error);
        sqlite3_reset(insertion);
    }
    sqlite3_finalize(validation);
    sqlite3_finalize(insertion);
    return ok;
}

/* The immutable workshop also pins the start policy. No parallel save setting. */
static bool valid_start(sqlite3 *db, TdError *error)
{
    const char *sql =
        "SELECT json_type(document,'$.treedaleStart') IS NULL OR ("
        " (SELECT count(*) FROM json_each(document) WHERE key='treedaleStart')=1"
        " AND json_type(document,'$.treedaleStart')='object'"
        " AND instr(document->'$.treedaleStart','\\u0000')=0"
        " AND (SELECT count(*)=count(DISTINCT key) AND min(key IN ('location','seconds','copper','items'))"
        " FROM json_each(document,'$.treedaleStart'))"
        " AND json_type(document,'$.treedaleStart.seconds')='integer'"
        " AND json_extract(document,'$.treedaleStart.seconds') BETWEEN 0 AND 86399"
        " AND json_type(document,'$.treedaleStart.copper')='integer'"
        " AND json_extract(document,'$.treedaleStart.copper') BETWEEN 0 AND 1000000"
        " AND json_type(document,'$.treedaleStart.location')='text'"
        " AND (SELECT count(*)=1 AND min(gm_only=0 AND length(CAST(title AS BLOB))<=127"
        " AND length(CAST(id AS BLOB))<=127) FROM world_record WHERE kind='location'"
        " AND title=json_extract(document,'$.treedaleStart.location') COLLATE NOCASE)"
        " AND (json_type(document,'$.treedaleStart.items') IS NULL OR ("
        " json_type(document,'$.treedaleStart.items')='object'"
        " AND (SELECT count(*)<=60 AND count(DISTINCT lower(key))=count(*)"
        " AND coalesce(min(type='integer' AND value BETWEEN 1 AND 999 AND length(trim(key))>0"
        " AND length(CAST(key AS BLOB))<=127),1) FROM json_each(document,'$.treedaleStart.items')))))"
        " FROM workshop WHERE id=1";
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, sql, error)) return false;
    bool ok = sqlite3_step(row) == SQLITE_ROW && sqlite3_column_int(row, 0);
    sqlite3_finalize(row);
    return ok || td_fail(error, "Invalid treedaleStart. Check the unique public location, seconds, copper and items.");
}

static bool initialize_save(sqlite3 *db, const char *text, TdError *error)
{
    int applications, version;
    if (!read_integer(db, "PRAGMA application_id", &applications, error)
        || !read_integer(db, "PRAGMA user_version", &version, error)) return false;

    sqlite3_stmt *statement = NULL;
    if (applications == APPLICATION_ID && version >= 1 && version <= TD_SAVE_VERSION) {
        if (!td_prepare(db, &statement, "SELECT document=?1 FROM workshop WHERE id=1", error)) return false;
        td_bind_text(statement, 1, text);
        bool same = sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0);
        sqlite3_finalize(statement);
        if (!same) return td_fail(error, "This save already has a different workshop. Use a new save path.");
        return version == TD_SAVE_VERSION || td_save_migrate(db, version, error);
    }

    int tables;
    if (!read_integer(db, "SELECT count(*) FROM sqlite_schema WHERE name NOT LIKE 'sqlite_%'",
                      &tables, error)) return false;
    if (applications || version || tables) {
        return td_fail(error, "The destination is an existing database or an unsupported Treedale save.");
    }
    if (!td_execute(db, schema, error)
        || !td_prepare(db, &statement, "INSERT INTO workshop(id,document) VALUES (1,?1)", error)) return false;
    td_bind_text(statement, 1, text);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok && index_workshop(db, error) && valid_start(db, error) && td_save_migrate(db, 0, error);
}

static bool load_scene_file(TdCampaign *campaign, const char *path, bool detail, TdError *error)
{
    char *document = read_workshop(path, error);
    if (!document) return false;
    bool ok = detail ? td_game_detail_prop(campaign, document, error)
                     : td_game_prepare_scene(campaign, document, error);
    free(document);
    return ok;
}

bool td_actor_build_file(TdCampaign *campaign, const char *id, const char *path, TdError *error)
{
    char *document = read_workshop(path, error);
    if (!document) return false;
    bool ok = td_actor_build(campaign, id, document, error);
    free(document);
    return ok;
}

bool td_game_prepare_scene_file(TdCampaign *campaign, const char *path, TdError *error)
{
    return load_scene_file(campaign, path, false, error);
}

bool td_game_detail_prop_file(TdCampaign *campaign, const char *path, TdError *error)
{
    return load_scene_file(campaign, path, true, error);
}

bool td_campaign_init(const char *save, const char *workshop, TdError *error)
{
    char *text = read_workshop(workshop, error);
    if (!text) return false;
    sqlite3 *db = open_database(save, true, error);
    bool ok = db && valid_workshop(db, text, error) && td_execute(db, "BEGIN IMMEDIATE", error);
    if (ok) ok = td_close_transaction(db, initialize_save(db, text, error), error);
    sqlite3_close(db);
    free(text);
    return ok;
}

TdCampaign *td_campaign_open(const char *save, TdError *error)
{
    sqlite3 *db = open_database(save, false, error);
    if (!db) return NULL;
    int application, version;
    bool ok = read_integer(db, "PRAGMA application_id", &application, error)
        && read_integer(db, "PRAGMA user_version", &version, error);
    if (ok && (application != APPLICATION_ID || version < 1 || version > TD_SAVE_VERSION)) {
        ok = td_fail(error, "This file is not a supported Treedale campaign save.");
    }
    if (ok && version < TD_SAVE_VERSION) {
        ok = td_execute(db, "BEGIN IMMEDIATE", error);
        if (ok) {
            bool ready = read_integer(db, "PRAGMA user_version", &version, error)
                && (version == TD_SAVE_VERSION || td_save_migrate(db, version, error));
            ok = td_close_transaction(db, ready, error);
        }
    }
    TdCampaign *campaign = ok ? malloc(sizeof *campaign) : NULL;
    if (!campaign) {
        if (ok) td_fail(error, "Out of memory opening campaign.");
        sqlite3_close(db);
        return NULL;
    }
    *campaign = (TdCampaign){.db = db};
    return campaign;
}

void td_campaign_close(TdCampaign *campaign)
{
    if (campaign) {
        td_catalog_close(campaign->catalog);
        sqlite3_close(campaign->db);
        free(campaign);
    }
}

bool td_campaign_use_catalog(TdCampaign *campaign, const char *path, TdError *error)
{
    TdCatalog *catalog = td_catalog_open(path, error);
    if (!catalog) return false;
    td_catalog_close(campaign->catalog);
    campaign->catalog = catalog;
    return true;
}

bool td_valid_id(const char *id)
{
    const char allowed[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
    if (!id) return false;
    size_t length = strspn(id, allowed);
    return length > 0 && length <= TD_MAX_ACTOR_ID && id[length] == '\0';
}

bool td_actor_add(TdCampaign *campaign, const TdActor *actor, TdError *error)
{
    if (!memchr(actor->id, '\0', sizeof actor->id) || !td_valid_id(actor->id)
        || !memchr(actor->name, '\0', sizeof actor->name) || !actor->name[0]
        || actor->level < 1 || actor->level > 20 || actor->species < TD_SPECIES_UNSET || actor->species > TD_HALF_ELF
        || actor->proficient_skills >= (UINT32_C(1) << TD_SKILL_COUNT)) {
        return td_fail(error, "Invalid actor ID, name, level or proficiencies.");
    }
    if (actor->character_class > TD_ROGUE || actor->background > TD_MIDDLE_RING_URCHIN
        || (actor->character_class == TD_ROGUE && actor->level != 1))
        return td_fail(error, "Invalid character profile. Rogue supports level 1.");
    uint32_t experts = actor->expertise;
    int picks = 0;
    for (uint32_t bits = experts; bits; bits &= bits - 1) ++picks;
    if ((experts & ~actor->proficient_skills) || (experts && actor->character_class != TD_ROGUE)
        || picks > 2)
        return td_fail(error, "Expertise requires up to two proficient rogue skills.");
    for (int i = 0; i < TD_ABILITY_COUNT; ++i) {
        if (actor->ability[i] < 1 || actor->ability[i] > 30) {
            return td_fail(error, "Ability scores must be between 1 and 30.");
        }
    }
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO actor(id,name,level,str,dex,con,intel,wis,cha,skills,species,class_id,background,expertise)"
        " VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, actor->id);
    td_bind_text(statement, 2, actor->name);
    sqlite3_bind_int(statement, 3, actor->level);
    for (int i = 0; i < TD_ABILITY_COUNT; ++i) sqlite3_bind_int(statement, i + 4, actor->ability[i]);
    sqlite3_bind_int(statement, 10, (int)actor->proficient_skills);
    sqlite3_bind_int(statement, 11, actor->species);
    sqlite3_bind_int(statement, 12, actor->character_class);
    sqlite3_bind_int(statement, 13, actor->background);
    sqlite3_bind_int(statement, 14, (int)actor->expertise);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_actor_get(TdCampaign *campaign, const char *id, TdActor *actor, TdError *error)
{
    if (!td_valid_id(id)) return td_fail(error, "Invalid actor ID.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT name,level,str,dex,con,intel,wis,cha,skills,species,class_id,background,expertise,"
                                 " (SELECT target FROM game_event WHERE action='start' AND actor_id=?1 LIMIT 1)"
                                 " FROM actor WHERE id=?1", error)) return false;
    td_bind_text(statement, 1, id);
    int status = sqlite3_step(statement);
    if (status == SQLITE_ROW) {
        *actor = (TdActor){0};
        snprintf(actor->id, sizeof actor->id, "%s", id);
        snprintf(actor->name, sizeof actor->name, "%s", td_column_text(statement, 0));
        actor->level = sqlite3_column_int(statement, 1);
        for (int i = 0; i < TD_ABILITY_COUNT; ++i) actor->ability[i] = sqlite3_column_int(statement, i + 2);
        actor->proficient_skills = (uint32_t)sqlite3_column_int(statement, 8);
        actor->species = sqlite3_column_int(statement, 9);
        actor->character_class = sqlite3_column_int(statement, 10);
        actor->background = sqlite3_column_int(statement, 11);
        actor->expertise = (uint32_t)sqlite3_column_int(statement, 12);
        td_profile_traits(actor, td_column_text(statement, 13));
    } else if (status == SQLITE_DONE) {
        td_fail(error, "No actor with ID '%s'.", id);
    } else {
        td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    }
    sqlite3_finalize(statement);
    return status == SQLITE_ROW;
}

int td_skill_find(const char *name)
{
    for (int i = 0; i < TD_SKILL_COUNT; ++i) {
        if (!strcmp(skills[i].name, name)) return i;
    }
    return -1;
}

bool td_actor_effective(TdCampaign *campaign, const char *id, TdActor *actor, TdError *error)
{
    return td_actor_get(campaign, id, actor, error) && td_gear_apply_abilities(campaign->db, actor, error);
}

const char *td_skill_name(int skill)
{
    return skill >= 0 && skill < TD_SKILL_COUNT ? skills[skill].name : NULL;
}

TdAbility td_skill_ability(int skill)
{
    return skill >= 0 && skill < TD_SKILL_COUNT ? skills[skill].ability : TD_STR;
}

int td_skill_modifier(const TdActor *actor, int skill)
{
    if (!td_skill_name(skill)) return 0;
    int modifier = actor->ability[skills[skill].ability] / 2 - 5;
    if (actor->proficient_skills & (UINT32_C(1) << skill)) {
        int proficiency = 2 + (actor->level - 1) / 4;
        modifier += proficiency;
        if (actor->expertise & (UINT32_C(1) << skill)) modifier += proficiency;
    }
    return modifier;
}

int td_random_die(int sides)
{
    if (sides < 2 || sides > 256) return 0;
    FILE *source = fopen("/dev/urandom", "rb");
    if (!source) return 0;
    int byte;
    do {
        byte = fgetc(source);
    } while (byte >= 256 - 256 % sides);
    fclose(source);
    return byte == EOF ? 0 : byte % sides + 1;
}

static int system_d20(void *unused)
{
    (void)unused;
    return td_random_die(20);
}

static bool valid_check(const TdCheck *check)
{
    if (!td_valid_id(check->id) || !td_valid_id(check->actor_id) || !td_skill_name(check->skill)
        || check->dc < 1 || check->dc > 99 || check->edge < TD_NORMAL || check->edge > TD_DISADVANTAGE
        || check->manual_first < 0 || check->manual_first > 20
        || check->manual_second < 0 || check->manual_second > 20) return false;
    if (check->passive) return !check->manual_first && !check->manual_second;
    return check->manual_first || !check->manual_second;
}

static TdCheck check_from_row(sqlite3_stmt *statement)
{
    return (TdCheck){
        .id = td_column_text(statement, 0), .actor_id = td_column_text(statement, 1),
        .skill = sqlite3_column_int(statement, 2), .dc = sqlite3_column_int(statement, 3),
        .passive = sqlite3_column_int(statement, 4) != 0, .edge = (TdEdge)sqlite3_column_int(statement, 5),
        .manual_first = sqlite3_column_int(statement, 6), .manual_second = sqlite3_column_int(statement, 7),
    };
}

static TdCheckResult result_from_row(sqlite3_stmt *statement)
{
    return (TdCheckResult){
        .modifier = sqlite3_column_int(statement, 8), .first = sqlite3_column_int(statement, 9),
        .second = sqlite3_column_int(statement, 10), .kept = sqlite3_column_int(statement, 11),
        .total = sqlite3_column_int(statement, 12), .success = sqlite3_column_int(statement, 13) != 0,
    };
}

#define CHECK_COLUMNS "id,actor_id,skill,dc,passive,edge,manual_first,manual_second,modifier,first,second,kept,total,success"

static bool same_check(const TdCheck *submitted, const TdCheck *recorded)
{
    return !strcmp(submitted->actor_id, recorded->actor_id)
        && submitted->skill == recorded->skill && submitted->dc == recorded->dc
        && submitted->passive == recorded->passive && submitted->edge == recorded->edge
        && submitted->manual_first == recorded->manual_first
        && submitted->manual_second == recorded->manual_second;
}

static bool find_replay(sqlite3 *db, const TdCheck *check, TdCheckResult *result,
                        bool *found, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT " CHECK_COLUMNS " FROM check_event WHERE id=?1", error)) return false;
    td_bind_text(statement, 1, check->id);
    int status = sqlite3_step(statement);
    bool ok = true;
    *found = status == SQLITE_ROW;
    if (*found) {
        TdCheck recorded = check_from_row(statement);
        ok = same_check(check, &recorded)
            || td_fail(error, "Check ID '%s' already belongs to a different command.", check->id);
        if (ok) {
            *result = result_from_row(statement);
            result->replayed = true;
        }
    } else if (status != SQLITE_DONE) {
        ok = td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    }
    sqlite3_finalize(statement);
    return ok;
}

static bool resolve_check(const TdCheck *check, const TdActor *actor, TdEdge edge, TdD20 die,
                          void *context, TdCheckResult *result, TdError *error)
{
    *result = (TdCheckResult){.modifier = td_skill_modifier(actor, check->skill)};
    if (check->passive) {
        int shift = edge == TD_ADVANTAGE ? 5 : edge == TD_DISADVANTAGE ? -5 : 0;
        result->total = 10 + result->modifier + shift;
    } else {
        if (check->manual_first && (check->manual_second != 0) != (edge != TD_NORMAL))
            return td_fail(error, "This check needs %s manual d20 face%s.",
                           edge == TD_NORMAL ? "one" : "two", edge == TD_NORMAL ? "" : "s");
        result->first = check->manual_first ? check->manual_first : die(context);
        if (result->first < 1 || result->first > 20) return td_fail(error, "The die source did not return a d20 face.");
        result->kept = result->first;
        if (edge != TD_NORMAL) {
            result->second = check->manual_second ? check->manual_second : die(context);
            if (result->second < 1 || result->second > 20) return td_fail(error, "The die source did not return a d20 face.");
            if ((edge == TD_ADVANTAGE && result->second > result->first)
                || (edge == TD_DISADVANTAGE && result->second < result->first)) {
                result->kept = result->second;
            }
        }
        result->total = result->kept + result->modifier;
    }
    result->success = result->total >= check->dc;
    return true;
}

static bool record_check(sqlite3 *db, const TdCheck *check, const TdCheckResult *result, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "INSERT INTO check_event(" CHECK_COLUMNS ")"
        " VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14)", error)) return false;
    td_bind_text(statement, 1, check->id);
    td_bind_text(statement, 2, check->actor_id);
    const int values[] = {
        check->skill, check->dc, check->passive, check->edge, check->manual_first, check->manual_second,
        result->modifier, result->first, result->second, result->kept, result->total, result->success,
    };
    for (size_t i = 0; i < sizeof values / sizeof values[0]; ++i) {
        sqlite3_bind_int(statement, (int)i + 3, values[i]);
    }
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool submit_check(TdCampaign *campaign, const TdCheck *check, TdD20 die,
                         void *die_context, TdCheckResult *result, bool own_transaction, TdError *error)
{
    if (!valid_check(check)) return td_fail(error, "Invalid check inputs or manual dice.");
    sqlite3 *db = campaign->db;
    if (own_transaction && !td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    TdCheckResult resolved;
    bool found;
    bool ok = find_replay(db, check, &resolved, &found, error);
    if (ok && !found) {
        TdActor actor;
        TdEdge edge = check->edge;
        TdAbility ability = skills[check->skill].ability;
        ok = td_actor_effective(campaign, check->actor_id, &actor, error);
        ok = ok && (ability > TD_CON || td_load_skill_edge(campaign, &actor, ability, &edge, error))
            && td_contagion_skill_edge(db, check->actor_id, ability, &edge, error);
        /* Stealth has only the requested advantage and any number of
           disadvantages from armor, load or disease. Cancel just once. */
        if (ok && actor.armor_stealth && check->skill == td_skill_find("stealth"))
            edge = check->edge == TD_ADVANTAGE ? TD_NORMAL : TD_DISADVANTAGE;
        ok = ok && resolve_check(check, &actor, edge, die ? die : system_d20, die_context, &resolved, error)
            && record_check(db, check, &resolved, error);
    }
    if (own_transaction) ok = td_close_transaction(db, ok, error);
    if (!ok) return false;
    *result = resolved;
    return true;
}

bool td_check_submit(TdCampaign *campaign, const TdCheck *check, TdD20 die,
                     void *die_context, TdCheckResult *result, TdError *error)
{
    return submit_check(campaign, check, die, die_context, result, true, error);
}

bool td_check_submit_in_transaction(TdCampaign *campaign, const TdCheck *check, TdD20 die,
                                    void *die_context, TdCheckResult *result, TdError *error)
{
    if (sqlite3_txn_state(campaign->db, "main") != SQLITE_TXN_WRITE)
        return td_fail(error, "Check submission requires a write transaction.");
    return submit_check(campaign, check, die, die_context, result, false, error);
}

bool td_check_history(TdCampaign *campaign, TdCheckVisitor visit, void *context, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT " CHECK_COLUMNS " FROM check_event ORDER BY sequence", error)) return false;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        TdCheck check = check_from_row(statement);
        TdCheckResult result = result_from_row(statement);
        visit(context, &check, &result);
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_world_list(TdCampaign *campaign, bool gm_view, TdWorldVisitor visit,
                   void *context, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT kind,id,title,gm_only FROM world_record"
                                 " WHERE ?1 OR gm_only=0 ORDER BY kind,id", error)) return false;
    sqlite3_bind_int(statement, 1, gm_view);
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        visit(context, td_column_text(statement, 0), td_column_text(statement, 1),
              td_column_text(statement, 2), sqlite3_column_int(statement, 3) != 0);
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}
