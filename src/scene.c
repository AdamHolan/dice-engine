#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TD_PROP_FIRE_SECONDS = 6, TD_PROP_FIRE_DAMAGE = 2 };

typedef struct {
    TdScenePropView view;
    char description[256], material[32];
    char exit_id[TD_LOCATION_ID_SIZE], water_target[TD_MAX_ACTOR_ID + 1];
    double pounds;
    int dc, leverage;
    bool needs_light;
} TdProp;

bool td_scene_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE opened_scene(location TEXT PRIMARY KEY REFERENCES world_record(id));"
        "INSERT OR IGNORE INTO opened_scene SELECT location_id FROM play_state;"
        "INSERT OR IGNORE INTO opened_scene SELECT w.id FROM game_event g JOIN world_record w"
        " ON w.kind='location' AND (w.title=g.target COLLATE NOCASE OR w.id=g.target) WHERE g.action='move';"
        "CREATE TABLE scene(location TEXT PRIMARY KEY REFERENCES world_record(id),"
        " description TEXT NOT NULL, ambient_light INTEGER NOT NULL CHECK(ambient_light IN (0,1)));"
        "CREATE TABLE scene_prop(location TEXT NOT NULL REFERENCES scene(location) ON DELETE CASCADE,"
        " id TEXT NOT NULL, name TEXT NOT NULL, description TEXT NOT NULL, material TEXT NOT NULL,"
        " pounds REAL NOT NULL CHECK(pounds BETWEEN 0 AND 1000000), dc INTEGER NOT NULL CHECK(dc BETWEEN 0 AND 30),"
        " leverage INTEGER NOT NULL CHECK(leverage BETWEEN 0 AND 4), needs_light INTEGER NOT NULL,"
        " realized INTEGER NOT NULL, is_light INTEGER NOT NULL, lit INTEGER NOT NULL,"
        " moved INTEGER NOT NULL DEFAULT 0, wet INTEGER NOT NULL DEFAULT 0, water_open INTEGER NOT NULL DEFAULT 0,"
        " exit_id TEXT REFERENCES world_record(id), water_target TEXT,"
        " PRIMARY KEY(location,id), FOREIGN KEY(location,water_target) REFERENCES scene_prop(location,id)"
        " DEFERRABLE INITIALLY DEFERRED);"
        "PRAGMA user_version=19;", error);
}

bool td_scene_open(sqlite3 *db, const char *location, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "INSERT OR IGNORE INTO opened_scene(location) VALUES(?1)", error)) return false;
    td_bind_text(statement, 1, location);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_scene_damage_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS scene_prop_damage (location TEXT NOT NULL, prop TEXT NOT NULL,"
        " hp INTEGER NOT NULL CHECK(hp>=0), PRIMARY KEY(location,prop),"
        " FOREIGN KEY(location,prop) REFERENCES scene_prop(location,id) ON DELETE CASCADE);", error);
}

bool td_scene_fire_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS scene_prop_fire (location TEXT NOT NULL, prop TEXT NOT NULL,"
        " next_tick INTEGER NOT NULL, PRIMARY KEY(location,prop),"
        " FOREIGN KEY(location,prop) REFERENCES scene_prop(location,id) ON DELETE CASCADE);"
        "CREATE INDEX IF NOT EXISTS scene_fire_next ON scene_prop_fire(next_tick,location,prop);"
        "INSERT OR IGNORE INTO scene_prop_fire SELECT p.location,p.id,s.seconds+6"
        " FROM scene_prop p CROSS JOIN play_state s WHERE p.lit AND NOT p.is_light AND NOT p.wet;", error);
}

static bool text_field(sqlite3_stmt *row, int col, char *out, size_t size, bool required)
{
    if (sqlite3_column_type(row, col) == SQLITE_NULL) return !required;
    const char *text = td_column_text(row, col);
    int bytes = sqlite3_column_bytes(row, col);
    if (sqlite3_column_type(row, col) != SQLITE_TEXT || bytes < (required ? 1 : 0) || (size_t)bytes >= size
        || strlen(text) != (size_t)bytes) return false;
    memcpy(out, text, (size_t)bytes + 1);
    return true;
}

static bool number_field(sqlite3_stmt *row, int col, double max, bool integer, double *out)
{
    int type = sqlite3_column_type(row, col);
    if (type == SQLITE_NULL) return true;
    double value = sqlite3_column_double(row, col);
    if ((type != SQLITE_INTEGER && (integer || type != SQLITE_FLOAT)) || !(value >= 0 && value <= max))
        return false;
    *out = value;
    return true;
}

static bool bool_field(sqlite3_stmt *row, int col, bool *out)
{
    if (sqlite3_column_type(row, col) == SQLITE_NULL) return true;
    const char *type = td_column_text(row, col);
    if (!strcmp(type, "true")) *out = true;
    else if (!strcmp(type, "false")) *out = false;
    else return false;
    return true;
}

static bool store_prop(sqlite3 *db, sqlite3_stmt *row, const char *location, bool detail, TdError *error)
{
    TdProp prop = {0};
    bool deferred = false;
    double dc = 0, leverage = 0;
    char blocks[TD_MAX_NAME + 1] = "", title[TD_MAX_NAME + 1];
    if (strcmp(td_column_text(row, 0), "object")
        || !text_field(row, 1, prop.view.id, sizeof prop.view.id, true) || !td_valid_id(prop.view.id)
        || !text_field(row, 2, prop.view.name, sizeof prop.view.name, !detail)
        || !text_field(row, 3, prop.description, sizeof prop.description, !detail)
        || !text_field(row, 4, prop.material, sizeof prop.material, false)
        || !number_field(row, 5, 1000000, false, &prop.pounds)
        || !number_field(row, 6, 30, true, &dc) || !number_field(row, 7, 4, true, &leverage)
        || !bool_field(row, 8, &prop.needs_light) || !bool_field(row, 9, &deferred)
        || !bool_field(row, 10, &prop.view.is_light) || !bool_field(row, 11, &prop.view.lit)
        || !text_field(row, 12, blocks, sizeof blocks, false)
        || !text_field(row, 13, prop.water_target, sizeof prop.water_target, false)
        || sqlite3_column_int(row, 14) != 0
        || (prop.view.lit && !prop.view.is_light) || (blocks[0] && !prop.pounds)
        || (prop.water_target[0] && (!td_valid_id(prop.water_target) || !strcmp(prop.view.id, prop.water_target)))) {
        return td_fail(error, "Invalid scene object definition.");
    }
    if (blocks[0] && !td_route(db, location, blocks, prop.exit_id, title, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *sql = detail ?
        "UPDATE scene_prop SET material=COALESCE(NULLIF(?5,''),material),pounds=?6,dc=?7,"
        " leverage=?8,realized=1,is_light=?11,lit=?12,exit_id=?13,water_target=?14"
        " WHERE location=?1 AND id=?2 AND NOT realized AND pounds=0 AND dc=0 AND leverage=0 AND NOT is_light"
        " AND exit_id IS NULL AND water_target IS NULL"
        " AND (?3='' OR name=?3) AND (?4='' OR description=?4)"
        " AND (?5='' OR material='' OR material=?5)"
        :
        "INSERT INTO scene_prop(location,id,name,description,material,pounds,dc,leverage,needs_light,realized,"
        " is_light,lit,exit_id,water_target) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    td_bind_text(statement, 2, prop.view.id);
    td_bind_text(statement, 3, prop.view.name);
    td_bind_text(statement, 4, prop.description);
    td_bind_text(statement, 5, prop.material);
    sqlite3_bind_double(statement, 6, prop.pounds);
    sqlite3_bind_int(statement, 7, (int)dc);
    sqlite3_bind_int(statement, 8, (int)leverage);
    if (!detail) {
        sqlite3_bind_int(statement, 9, prop.needs_light);
        sqlite3_bind_int(statement, 10, !deferred);
    }
    sqlite3_bind_int(statement, 11, prop.view.is_light);
    sqlite3_bind_int(statement, 12, prop.view.lit);
    if (prop.exit_id[0]) td_bind_text(statement, 13, prop.exit_id);
    if (prop.water_target[0]) td_bind_text(statement, 14, prop.water_target);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "Only a mentioned object with unassigned mechanics can be detailed."));
    sqlite3_finalize(statement);
    return ok;
}

bool td_prepare_scene_tx(sqlite3 *db, const char *document, bool detail, TdError *error)
{
    return td_scene_extend_tx(db, document, detail, NULL, error);
}

/* Validate the entire pinned draft, but never replay old objects or services. */
bool td_scene_extend_tx(sqlite3 *db, const char *document, bool detail, const char *patch, TdError *error)
{
    if (!document || strlen(document) > TD_SCENE_DRAFT_MAX) return td_fail(error, "A scene draft must be at most 32 KiB.");
    sqlite3_stmt *row = NULL;
    const char *header =
        "SELECT CASE WHEN json_valid(?1) THEN json_type(?1) END,"
        " CASE WHEN json_valid(?1) THEN json_extract(?1,'$.location') END,"
        " CASE WHEN json_valid(?1) THEN json_extract(?1,'$.description') END,"
        " CASE WHEN json_valid(?1) THEN json_type(?1,'$.ambient_light') END,"
        " CASE WHEN json_valid(?1) THEN json_type(?1,'$.objects') END,"
        " CASE WHEN json_valid(?1) THEN json_array_length(?1,'$.objects') END,"
        " CASE WHEN json_valid(?1) THEN EXISTS(SELECT 1 FROM json_each(?1)"
        " WHERE key IN ('layout','scene_id','schema_version','revision')) END,"
        " CASE WHEN json_valid(?1) THEN EXISTS(SELECT 1 FROM json_each(?1)"
        " WHERE key NOT IN ('location','description','ambient_light','objects','layout','scene_id','schema_version','revision'))"
        " END";
    if (!td_prepare(db, &row, header, error)) return false;
    td_bind_text(row, 1, document);
    char name[TD_MAX_NAME + 1] = "", location[TD_LOCATION_ID_SIZE], description[512] = "";
    bool lit = false;
    bool mapped = false;
    bool ok = sqlite3_step(row) == SQLITE_ROW && sqlite3_column_type(row, 0) == SQLITE_TEXT
        && !strcmp(td_column_text(row, 0), "object") && text_field(row, 1, name, sizeof name, true)
        && text_field(row, 2, description, sizeof description, !detail) && bool_field(row, 3, &lit)
        && sqlite3_column_type(row, 4) == SQLITE_TEXT && !strcmp(td_column_text(row, 4), "array")
        && (detail ? sqlite3_column_int(row, 5) == 1 : sqlite3_column_int(row, 5) <= TD_SCENE_PROPS_MAX)
        && !sqlite3_column_int(row, 7);
    if (ok) mapped = sqlite3_column_int(row, 6) != 0;
    sqlite3_finalize(row);
    if (!ok) return detail ? td_fail(error, "Object details need a location and exactly one object.")
                          : td_fail(error, "Scene draft needs a location, description and up to %d objects.", TD_SCENE_PROPS_MAX);
    if (!td_find_location(db, name, location, error)) return false;
    if (!detail && !mapped && !strcmp(location, TD_POCKET_ID))
        return td_fail(error, "The interior needs a versioned scene map.");
    if (detail && mapped) return td_fail(error, "A detail can give a prop mechanics within its saved placement.");
    const char *insert =
        "INSERT INTO scene(location,description,ambient_light) SELECT ?1,?2,?3"
        " WHERE NOT EXISTS(SELECT 1 FROM opened_scene WHERE location=?1)"
        " ON CONFLICT(location) DO NOTHING";
    if (!detail && !patch) {
        if (!td_prepare(db, &row, insert, error)) return false;
        td_bind_text(row, 1, location);
        td_bind_text(row, 2, description);
        sqlite3_bind_int(row, 3, lit);
        ok = td_step_done(db, row, error) && (sqlite3_changes(db) == 1
            || td_fail(error, "That scene is already prepared or has been visited."));
        sqlite3_finalize(row);
        if (!ok) return false;
    }
    const char *objects =
        "WITH objects AS (SELECT type,CASE WHEN type='object' THEN value ELSE '{}' END AS body"
        " FROM json_each(?1,'$.objects'))"
        " SELECT type,json_extract(body,'$.id'),json_extract(body,'$.name'),json_extract(body,'$.description'),"
        " json_extract(body,'$.material'),json_extract(body,'$.weight_lb'),json_extract(body,'$.move_dc'),"
        " json_extract(body,'$.leverage'),json_type(body,'$.needs_light'),json_type(body,'$.deferred'),"
        " json_type(body,'$.light'),json_type(body,'$.lit'),json_extract(body,'$.blocks_exit'),"
        " json_extract(body,'$.water_target'),EXISTS(SELECT 1 FROM json_each(body) WHERE key NOT IN"
        " ('id','name','description','material','weight_lb','move_dc','leverage','needs_light','deferred',"
        " 'light','lit','blocks_exit','water_target')) FROM objects";
    if (!td_prepare(db, &row, objects, error)) return false;
    td_bind_text(row, 1, patch ? patch : document);
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW && ok) ok = store_prop(db, row, location, detail, error);
    sqlite3_finalize(row);
    return ok && (status == SQLITE_DONE || td_fail(error, "Could not read scene objects: %s", sqlite3_errmsg(db)))
        && (!mapped || (td_scene_map_prepare(db, location, document, patch, error)
                        && (patch || (td_services_prepare(db, location, document, error)
                        && td_lots_prepare(db, location, document, error)))));
}

static bool commit_scene(TdCampaign *campaign, const char *document, bool detail, TdError *error)
{
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    return td_close_transaction(db, td_prepare_scene_tx(db, document, detail, error), error);
}

bool td_game_prepare_scene(TdCampaign *campaign, const char *document, TdError *error)
{
    return commit_scene(campaign, document, false, error);
}

bool td_game_detail_prop(TdCampaign *campaign, const char *document, TdError *error)
{
    return commit_scene(campaign, document, true, error);
}

bool td_scene_route(sqlite3 *db, const char *from, const char *to, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
                    "SELECT p.name FROM scene_prop p LEFT JOIN scene_prop_damage d ON d.location=p.location AND d.prop=p.id"
                    " WHERE p.location=?1 AND p.exit_id=?2 AND p.moved=0 AND COALESCE(d.hp,1)>0 LIMIT 1", error))
        return false;
    td_bind_text(statement, 1, from);
    td_bind_text(statement, 2, to);
    int row = sqlite3_step(statement);
    bool ok = row == SQLITE_DONE;
    if (row == SQLITE_ROW) td_fail(error, "%s blocks that way.", td_column_text(statement, 0));
    else if (!ok) td_fail(error, "Could not read route obstructions.");
    sqlite3_finalize(statement);
    return ok;
}

static bool scene_light(sqlite3 *db, const char *location, bool *found, bool *lit, bool *magical,
                        char *description, size_t len, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT description, ambient_light OR EXISTS"
        " (SELECT 1 FROM scene_prop p WHERE p.location=s.location AND p.lit),"
        " (SELECT draft->>'$.layout.magical_darkness' FROM scene_map WHERE location=s.location)"
        " FROM scene s WHERE location=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    int row = sqlite3_step(statement);
    *found = row == SQLITE_ROW;
    *magical = *found && sqlite3_column_int(statement, 2);
    *lit = *found && !*magical && sqlite3_column_int(statement, 1);
    if (*found && description) snprintf(description, len, "%s", td_column_text(statement, 0));
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || row == SQLITE_DONE || td_fail(error, "Could not read scene lighting.");
}

bool td_scene_refresh_light(sqlite3 *db, const char *location, TdEncounter *encounter, TdError *error)
{
    bool found, lit;
    if (!scene_light(db, location, &found, &lit, &encounter->magical_darkness, NULL, 0, error)) return false;
    encounter->scene_dark = found && !lit;
    return true;
}

#define PROP_COLUMNS "id,name,description,material,pounds,dc,leverage,needs_light,realized,is_light,lit,moved,wet," \
                     "water_open,COALESCE(exit_id,''),COALESCE(water_target,'')," \
                     "COALESCE((SELECT hp FROM scene_prop_damage WHERE location=scene_prop.location AND prop=scene_prop.id),-1)," \
                     "EXISTS(SELECT 1 FROM scene_prop_fire WHERE location=scene_prop.location AND prop=scene_prop.id)"

typedef struct { const char *name; int ac; bool flammable; } TdPropMaterial;

static TdPropMaterial material_profile(const char *material)
{
    /* OGM's SRD object AC table, src/lib/srd/objects.ts. */
    static const TdPropMaterial materials[] = {
        {"cloth", 11, true}, {"paper", 11, true}, {"rope", 11, true}, {"wood", 15, true},
        {"crystal", 13, false}, {"glass", 13, false}, {"ice", 13, false}, {"bone", 15, false},
        {"stone", 17, false}, {"iron", 19, false}, {"steel", 19, false}, {"mithral", 21, false},
        {"adamantine", 23, false},
    };
    for (size_t i = 0; i < sizeof materials / sizeof materials[0]; ++i) {
        if (!sqlite3_stricmp(material, materials[i].name)) return materials[i];
    }
    return (TdPropMaterial){0};
}

static void read_prop(sqlite3_stmt *row, TdProp *prop)
{
    *prop = (TdProp){0};
    snprintf(prop->view.id, sizeof prop->view.id, "%s", td_column_text(row, 0));
    snprintf(prop->view.name, sizeof prop->view.name, "%s", td_column_text(row, 1));
    snprintf(prop->description, sizeof prop->description, "%s", td_column_text(row, 2));
    snprintf(prop->material, sizeof prop->material, "%s", td_column_text(row, 3));
    prop->pounds = sqlite3_column_double(row, 4);
    prop->dc = sqlite3_column_int(row, 5);
    prop->leverage = sqlite3_column_int(row, 6);
    prop->needs_light = sqlite3_column_int(row, 7) != 0;
    prop->view.realized = sqlite3_column_int(row, 8) != 0;
    prop->view.is_light = sqlite3_column_int(row, 9) != 0;
    prop->view.lit = sqlite3_column_int(row, 10) != 0;
    prop->view.moved = sqlite3_column_int(row, 11) != 0;
    prop->view.wet = sqlite3_column_int(row, 12) != 0;
    prop->view.water_open = sqlite3_column_int(row, 13) != 0;
    snprintf(prop->exit_id, sizeof prop->exit_id, "%s", td_column_text(row, 14));
    snprintf(prop->water_target, sizeof prop->water_target, "%s", td_column_text(row, 15));
    prop->view.water_control = prop->water_target[0] != '\0';
    prop->view.anchor = prop->leverage > 0;
    prop->view.movable = prop->pounds > 0;
    TdPropMaterial material = material_profile(prop->material);
    prop->view.armor_class = prop->view.movable ? material.ac : 0;
    prop->view.flammable = material.flammable;
    prop->view.burning = sqlite3_column_int(row, 17) != 0;
    if (prop->view.armor_class) {
        prop->view.max_hp = 18; /* Resilient Medium object for the initial one-square profile. */
        int hp = sqlite3_column_int(row, 16);
        prop->view.hp = hp < 0 ? prop->view.max_hp : hp;
    }
}

static bool load_prop(sqlite3 *db, const char *location, const char *id, bool lit,
                      TdProp *prop, TdError *error)
{
    *prop = (TdProp){0};
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
                    "SELECT " PROP_COLUMNS " FROM scene_prop WHERE location=?1 AND id=?2"
                    " AND (?3 OR NOT needs_light)", error)) return false;
    td_bind_text(statement, 1, location);
    td_bind_text(statement, 2, id);
    sqlite3_bind_int(statement, 3, lit);
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) read_prop(statement, prop);
    sqlite3_finalize(statement);
    if (row == SQLITE_ROW) return td_scene_map_prop(db, location, &prop->view, error);
    return row == SQLITE_ROW || row == SQLITE_DONE || td_fail(error, "Could not read the scene object.");
}

bool td_prop_interaction_check(const TdScenePropView *prop, const TdEncounter *encounter,
                                bool examine, TdPropTargetCheck *check, TdError *error)
{
    if (!prop || !check || !prop->id[0])
        return td_fail(error, "A prop interaction check needs a resolved prop and output.");
    *check = (TdPropTargetCheck){.prop = *prop};
    if (encounter) {
        if (!encounter->count || !encounter->fighters[0].active)
            return td_fail(error, "A prop interaction check needs an active player.");
        bool placed = prop->x >= 1 && prop->x <= TD_BOARD_WIDTH
            && prop->y >= 1 && prop->y <= TD_BOARD_HEIGHT;
        if (!placed || !encounter->area_at[prop->y - 1][prop->x - 1])
            check->rejection = TD_TARGET_REJECT_OUT_OF_REACH;
        else {
            const TdFighter *player = &encounter->fighters[0];
            TdTargetGeometryCheck geometry;
            if (!td_target_geometry_check(encounter, (TdSquare){player->x, player->y},
                    (TdSquare){prop->x, prop->y}, 1, false, &geometry, error)) return false;
            if (!geometry.within_range) check->rejection = TD_TARGET_REJECT_OUT_OF_REACH;
            else if (!geometry.line_of_effect) check->rejection = TD_TARGET_REJECT_NO_LINE_OF_EFFECT;
        }
    } else if (!examine && !prop->reachable) check->rejection = TD_TARGET_REJECT_OUT_OF_REACH;
    if (check->rejection == TD_TARGET_REJECT_NONE && !examine && prop->max_hp && !prop->hp)
        check->rejection = TD_TARGET_REJECT_BROKEN;
    check->eligible = check->rejection == TD_TARGET_REJECT_NONE;
    return true;
}

bool td_scene_damage_target_check(sqlite3 *db, const TdPlayState *state, const char *id,
                                  TdPropTargetCheck *check, TdError *error)
{
    if (!db || !state || !check) return td_fail(error, "A prop-target query needs a database, state, and output.");
    *check = (TdPropTargetCheck){0};
    if (!td_valid_id(id)) return td_fail(error, "Name a scene object with prop:ID.");
    bool found, lit, magical;
    if (!scene_light(db, state->location_id, &found, &lit, &magical, NULL, 0, error)) return false;
    TdProp prop;
    if (!load_prop(db, state->location_id, id, lit || td_vision_in_dark(td_vision(state, NULL), magical, 0), &prop, error)) return false;
    check->prop = prop.view;
    if (!prop.view.id[0]) check->rejection = TD_TARGET_REJECT_NOT_FOUND;
    else if (!prop.view.max_hp || !prop.view.x || !prop.view.y)
        check->rejection = TD_TARGET_REJECT_NOT_TARGETABLE;
    else if (!prop.view.hp) check->rejection = TD_TARGET_REJECT_BROKEN;
    check->eligible = check->rejection == TD_TARGET_REJECT_NONE;
    return true;
}

bool td_scene_damage_target(sqlite3 *db, const TdPlayState *state, const char *id, TdScenePropView *target,
                            TdError *error)
{
    TdPropTargetCheck check;
    if (!td_scene_damage_target_check(db, state, id, &check, error)) return false;
    if (check.eligible) {
        *target = check.prop;
        return true;
    }
    TdTargetRef ref = {.kind = TD_TARGET_PROP};
    snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
    snprintf(ref.id, sizeof ref.id, "%s", id);
    td_error_set_target_candidate(error, &ref, check.rejection);
    switch (check.rejection) {
    case TD_TARGET_REJECT_NOT_FOUND:
        return td_fail(error, "There is no visible object with ID '%s' here.", id);
    case TD_TARGET_REJECT_NOT_TARGETABLE:
        return td_fail(error, "That object has no damageable placement.");
    case TD_TARGET_REJECT_BROKEN:
        return td_fail(error, "%s is already broken.", check.prop.name);
    default:
        return td_fail(error, "Invalid prop-target query result.");
    }
}

bool td_scene_view(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error)
{
    bool magical;
    if (!scene_light(db, state->location_id, &view->has_scene, &view->scene_lit, &magical,
                     view->description, sizeof view->description, error)) return false;
    if (!view->has_scene) return true;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
                    "SELECT " PROP_COLUMNS " FROM scene_prop WHERE location=?1 AND (?2 OR NOT needs_light)"
                    " ORDER BY rowid", error)) return false;
    td_bind_text(statement, 1, state->location_id);
    sqlite3_bind_int(statement, 2, view->scene_lit || td_vision_in_dark(td_vision(state, NULL), magical, 0));
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW && view->prop_count < TD_SCENE_PROPS_MAX) {
        TdProp prop;
        read_prop(statement, &prop);
        if (!td_scene_map_prop(db, state->location_id, &prop.view, error)) {
            sqlite3_finalize(statement);
            return false;
        }
        view->props[view->prop_count++] = prop.view;
    }
    sqlite3_finalize(statement);
    return (row == SQLITE_DONE || td_fail(error, "Could not read the scene's visible objects."))
        && td_scene_map_view(db, state->location_id, view, error);
}

typedef enum { EXAMINE, SHIFT, HAUL, OPEN_WATER, DOUSE, PROP_ACTIONS } PropAction;
static const char *const actions[PROP_ACTIONS] = {
    "examine-prop", "shift-prop", "haul-prop", "open-water", "douse-prop",
};

static int action_of(const char *action)
{
    for (int i = 0; i < PROP_ACTIONS; ++i) if (!strcmp(action, actions[i])) return i;
    return -1;
}

bool td_scene_action(const char *action)
{
    return action_of(action) >= 0 || !strcmp(action, "approach");
}

static bool record_prop_event(const TdPlayState *state, const char *id, const char *event,
                              const char *fields, bool selected, TdPlayDice *dice, TdError *error)
{
    size_t used = strlen(dice->scene_events);
    int count;
    TdTargetCandidate candidate = {.target = {.kind = TD_TARGET_PROP},
        .decision = TD_TARGET_CANDIDATE_SELECTED, .result_index = (int)dice->scene_event_count};
    snprintf(candidate.target.scene, sizeof candidate.target.scene, "%s", state->location_id);
    snprintf(candidate.target.id, sizeof candidate.target.id, "%s", id);
    char target_json[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64];
    if (!td_target_ref_json(&candidate.target, target_json, sizeof target_json))
        return td_fail(error, "Scene event has an invalid prop target reference.");
    if (selected)
        count = snprintf(dice->scene_events + used, sizeof dice->scene_events - used,
            "%s{\"type\":\"%s\",\"object\":\"%s\","
            "\"target_ref\":%s,"
            "\"candidates\":[{\"target\":%s,"
            "\"decision\":\"selected\",\"result_index\":%zu}]%s}",
            used ? "," : "", event, id, target_json, target_json,
            (size_t)candidate.result_index, fields);
    else
        count = snprintf(dice->scene_events + used, sizeof dice->scene_events - used,
            "%s{\"type\":\"%s\",\"object\":\"%s\","
            "\"target_ref\":%s%s}",
            used ? "," : "", event, id, target_json, fields);
    if (count < 0 || (size_t)count >= sizeof dice->scene_events - used)
        return td_fail(error, "Too many scene changes to record.");
    if (dice->receipt_owner.active
        && !td_receipt_ownership_add(dice, dice->receipt_owner.ref,
            (TdReceiptRef){TD_RECEIPT_SCENE_EVENT, dice->scene_event_count}, error)) return false;
    ++dice->scene_event_count;
    return true;
}

static bool change_prop(sqlite3 *db, const TdPlayState *state, const TdProp *prop,
                        const char *sql, const char *event, bool selected,
                        TdPlayDice *dice, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state->location_id);
    td_bind_text(statement, 2, prop->view.id);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok && record_prop_event(state, prop->view.id, event, "", selected, dice, error);
}

#define PROP_UPDATE(fields) "UPDATE scene_prop SET " fields " WHERE location=?1 AND id=?2"

static bool write_prop_state(sqlite3 *db, const char *sql, const char *location, const char *id,
                             sqlite3_int64 value, TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, location);
    td_bind_text(row, 2, id);
    if (sqlite3_bind_parameter_count(row) == 3) sqlite3_bind_int64(row, 3, value);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}

static bool extinguish_prop(sqlite3 *db, const char *location, const char *id, TdError *error)
{
    return write_prop_state(db, "DELETE FROM scene_prop_fire WHERE location=?1 AND prop=?2",
                            location, id, 0, error)
        && write_prop_state(db, PROP_UPDATE("lit=0"), location, id, 0, error);
}

static bool schedule_prop_fire(sqlite3 *db, const char *location, const char *id, sqlite3_int64 seconds, TdError *error)
{
    const char *sql = "INSERT INTO scene_prop_fire(location,prop,next_tick) VALUES(?1,?2,?3)"
                      " ON CONFLICT(location,prop) DO UPDATE SET next_tick=excluded.next_tick";
    return write_prop_state(db, sql, location, id, seconds + TD_PROP_FIRE_SECONDS, error);
}

static bool ignite_prop(sqlite3 *db, const char *location, const char *id, sqlite3_int64 seconds, TdError *error)
{
    return schedule_prop_fire(db, location, id, seconds, error)
        && write_prop_state(db, PROP_UPDATE("lit=1,realized=1"), location, id, 0, error);
}

static bool save_prop_hp(sqlite3 *db, const char *location, const char *id, int hp, TdError *error)
{
    const char *sql = "INSERT INTO scene_prop_damage(location,prop,hp) VALUES(?1,?2,?3)"
                      " ON CONFLICT(location,prop) DO UPDATE SET hp=excluded.hp";
    return write_prop_state(db, sql, location, id, hp, error)
        && (hp || extinguish_prop(db, location, id, error));
}

static bool douse(sqlite3 *db, const TdPlayState *state, const TdProp *prop, TdPlayDice *dice, TdError *error)
{
    return extinguish_prop(db, state->location_id, prop->view.id, error)
        && record_prop_event(state, prop->view.id, "light-extinguished", "", true, dice, error);
}

bool td_scene_damage_prop(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                          const TdScenePropView *target, const char *source, const char *damage_type,
                          const TdMeleeResult *attack, TdError *error)
{
    char fields[192];
    if (!attack->hit) {
        snprintf(fields, sizeof fields, ",\"source\":\"%s\",\"attack_total\":%d", source, attack->attack_total);
        snprintf(dice->result->message, sizeof dice->result->message, "%s misses %s (%d).",
                 source, target->name, attack->attack_total);
        return record_prop_event(state, target->id, "object-attack-missed", fields, true, dice, error);
    }
    int hp = attack->damage >= target->hp ? 0 : target->hp - attack->damage;
    if (!save_prop_hp(db, state->location_id, target->id, hp, error)) return false;
    snprintf(fields, sizeof fields,
             ",\"source\":\"%s\",\"damage_type\":\"%s\",\"damage\":%d,\"hp\":%d,\"attack_total\":%d,\"critical\":%s",
             source, damage_type, attack->damage, hp, attack->attack_total, attack->critical ? "true" : "false");
    size_t damage_event = dice->scene_event_count;
    if (!record_prop_event(state, target->id, "object-damaged", fields, true, dice, error)) return false;
    TdReceiptOwnerState previous_owner = td_receipt_owner_enter(dice,
        (TdReceiptRef){TD_RECEIPT_SCENE_EVENT, damage_event});
    bool ignites = hp && attack->damage > 0 && target->flammable && !target->lit && !target->wet
        && !strcmp(damage_type, "fire");
    if (!hp) {
        if (target->lit && !record_prop_event(state, target->id, "light-extinguished", "", false, dice, error))
            goto scene_damage_error;
        if (!record_prop_event(state, target->id, "object-broken", "", false, dice, error)
            || !td_load_terrain(db, state->location_id, encounter, error)) goto scene_damage_error;
    } else if (ignites && (!ignite_prop(db, state->location_id, target->id, state->seconds, error)
                           || !record_prop_event(state, target->id, "object-ignited", "", false, dice, error)))
        goto scene_damage_error;
    if ((ignites || (!hp && target->lit)) && !td_scene_refresh_light(db, state->location_id, encounter, error))
        goto scene_damage_error;
    td_receipt_owner_leave(dice, previous_owner);
    snprintf(dice->result->message, sizeof dice->result->message, "%s hits %s for %d %s damage.%s",
             source, target->name, attack->damage, damage_type, ignites ? " It catches fire." : hp ? "" : " It breaks.");
    return true;

scene_damage_error:
    td_receipt_owner_leave(dice, previous_owner);
    return false;
}

static bool report_prop_fire(const TdPlayState *state, TdPlayDice *dice, const char *location,
                             const char *id, int damage, int hp, const char *ignited_by, TdError *error)
{
    if (strcmp(state->location_id, location)) return true;
    size_t i = 0;
    while (i < dice->prop_fire_count && strcmp(dice->prop_fire[i].prop, id)) ++i;
    if (i == dice->prop_fire_count) {
        if (i == TD_SCENE_PROPS_MAX) return td_fail(error, "Too many props in the fire report.");
        ++dice->prop_fire_count;
        snprintf(dice->prop_fire[i].prop, sizeof dice->prop_fire[i].prop, "%s", id);
    }
    TdPropFireReport *report = &dice->prop_fire[i];
    report->ticks += !ignited_by;
    report->damage += damage;
    report->hp = hp;
    if (ignited_by) snprintf(report->ignited_by, sizeof report->ignited_by, "%s", ignited_by);
    report->broken = hp == 0;
    return true;
}

static bool spread_prop_fire(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, const char *location,
                             const TdScenePropView *source, sqlite3_int64 tick, TdError *error)
{
    if (!source->x || !source->y) return true;
    TdScenePropView neighbors[TD_SCENE_PROPS_MAX];
    size_t count = 0;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "SELECT " PROP_COLUMNS " FROM scene_prop"
                    " WHERE location=?1 AND NOT lit AND NOT wet ORDER BY id", error)) return false;
    td_bind_text(row, 1, location);
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        TdProp candidate;
        read_prop(row, &candidate);
        TdScenePropView *prop = &candidate.view;
        if (!prop->flammable || !prop->hp) continue;
        if (!td_scene_map_prop(db, location, prop, error)) {
            sqlite3_finalize(row);
            return false;
        }
        if (!prop->x || !prop->y || strcmp(prop->area, source->area)
            || abs(source->x - prop->x) + abs(source->y - prop->y) != 1) continue;
        if (count == TD_SCENE_PROPS_MAX) {
            sqlite3_finalize(row);
            return td_fail(error, "Too many props beside a flame.");
        }
        neighbors[count++] = *prop;
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not read nearby fire targets.");
    for (size_t i = 0; i < count; ++i) {
        const TdScenePropView *target = &neighbors[i];
        if (!ignite_prop(db, location, target->id, tick, error)
            || !report_prop_fire(state, dice, location, target->id, 0, target->hp, source->id, error)) return false;
    }
    return true;
}

bool td_scene_fire_clock(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    for (;;) {
        sqlite3_stmt *row = NULL;
        if (!td_prepare(db, &row, "SELECT location,prop,next_tick FROM scene_prop_fire WHERE next_tick<=?1"
                        " ORDER BY next_tick,location,prop LIMIT 1", error)) return false;
        sqlite3_bind_int(row, 1, state->seconds);
        int status = sqlite3_step(row);
        if (status != SQLITE_ROW) {
            sqlite3_finalize(row);
            if (status != SQLITE_DONE) return td_fail(error, "Could not read the scene fire clock.");
            break;
        }
        char location[TD_LOCATION_ID_SIZE], id[TD_MAX_ACTOR_ID + 1];
        snprintf(location, sizeof location, "%s", td_column_text(row, 0));
        snprintf(id, sizeof id, "%s", td_column_text(row, 1));
        sqlite3_int64 tick = sqlite3_column_int64(row, 2);
        sqlite3_finalize(row);
        TdProp prop;
        if (!load_prop(db, location, id, true, &prop, error)) return false;
        if (!prop.view.hp || prop.view.wet || !prop.view.lit) {
            if (!extinguish_prop(db, location, id, error)) return false;
            continue;
        }
        int damage = prop.view.hp < TD_PROP_FIRE_DAMAGE ? prop.view.hp : TD_PROP_FIRE_DAMAGE;
        int hp = prop.view.hp - damage;
        if (!save_prop_hp(db, location, id, hp, error)
            || !report_prop_fire(state, dice, location, id, damage, hp, NULL, error)) return false;
        if (hp && (!schedule_prop_fire(db, location, id, tick, error)
                   || !spread_prop_fire(db, state, dice, location, &prop.view, tick, error))) return false;
    }
    if (dice->prop_fire_count) {
        size_t used = strlen(dice->result->message);
        snprintf(dice->result->message + used, sizeof dice->result->message - used, " Fire advances nearby.");
    }
    return true;
}

static bool realize(sqlite3 *db, const TdPlayState *state, const TdProp *prop, TdPlayDice *dice, TdError *error)
{
    return prop->view.realized || (!prop->view.movable && !prop->view.anchor
                                    && !prop->view.is_light && !prop->view.water_control)
        || change_prop(db, state, prop, PROP_UPDATE("realized=1"), "object-realized", false, dice, error);
}

static bool shift(TdCampaign *campaign, TdPlayState *state, const TdProp *prop, const TdProp *anchor,
                  TdSquare destination, TdPlayDice *dice, TdError *error)
{
    if (!prop->view.movable) return td_fail(error, "That object has no position to shift here.");
    if (anchor && !anchor->view.anchor) return td_fail(error, "That object offers no hoist or tackle.");
    TdLoadView load;
    if (!td_load_read(campaign, state, &load, NULL, NULL, NULL, error)) return false;
    double limit = anchor ? load.lift_lb * anchor->leverage : load.push_lb;
    if (prop->pounds > limit) return td_fail(error, "You can move up to %.2f lb this way. %s weighs %.2f lb.",
                                          limit, prop->view.name, prop->pounds);
    if (!td_scene_shift_destination(campaign->db, state->location_id, &prop->view, &destination, error)) return false;
    if (!realize(campaign->db, state, prop, dice, error)
        || (anchor && !realize(campaign->db, state, anchor, dice, error))) return false;
    state->seconds += 6;
    if (prop->dc) {
        TdEdge edge = TD_NORMAL;
        if (!td_load_skill_edge(campaign, &state->actor, TD_STR, &edge, error)
            || !td_contagion_skill_edge(campaign->db, state->actor.id, TD_STR, &edge, error)) return false;
        int face = td_play_d20(dice, edge, error);
        if (!face) return false;
        int total = face + td_skill_modifier(&state->actor, td_skill_find("athletics"));
        dice->scene_check_total = total;
        dice->scene_check_dc = prop->dc;
        if (total < prop->dc) {
            snprintf(dice->result->message, sizeof dice->result->message,
                     "%s stays in place. Athletics %d against DC %d.", prop->view.name, total, prop->dc);
            return true;
        }
    }
    if (destination.x) {
        if (!td_scene_store_position(campaign->db, state->location_id, &prop->view, destination, error)) return false;
        char from[24] = "null", fields[96];
        if (prop->view.x) snprintf(from, sizeof from, "[%d,%d]", prop->view.x, prop->view.y);
        snprintf(fields, sizeof fields, ",\"from\":%s,\"to\":[%d,%d]", from, destination.x, destination.y);
        if (!record_prop_event(state, prop->view.id, "object-moved", fields, true, dice, error)) return false;
        snprintf(dice->result->message, sizeof dice->result->message, "You shift %s to %d,%d.",
                 prop->view.name, destination.x, destination.y);
    } else {
        if (!change_prop(campaign->db, state, prop, PROP_UPDATE("moved=1"), "object-moved", true, dice, error)) return false;
        snprintf(dice->result->message, sizeof dice->result->message, "You shift %s aside.%s",
                 prop->view.name, prop->exit_id[0] ? " The way is clear." : "");
    }
    return true;
}

bool td_scene_apply(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                    TdPlayDice *dice, TdError *error)
{
    sqlite3 *db = campaign->db;
    const char *target = dice->command->target;
    int action = action_of(dice->command->action);
    if (action < 0) {
        if (!td_scene_approach(db, state, dice, error)) return false;
        state->seconds += 6;
        return true;
    }
    char id[TD_MAX_ACTOR_ID + 1];
    bool moving = action == HAUL || action == SHIFT;
    size_t word = strcspn(target, " ");
    size_t length = strcspn(target, "| ");
    if (length >= sizeof id || (action == HAUL ? target[length] != '|'
        : length != word || (!moving && target[word])))
        return td_fail(error, action == HAUL ? "Use haul-prop OBJECT|TACKLE with an optional square." : "Name one object ID.");
    TdSquare destination = {0};
    if (moving && target[word]) {
        char trailing;
        if (sscanf(target + word + 1, "%2d,%2d%c", &destination.x, &destination.y, &trailing) != 2
            || destination.x < 1 || destination.x > TD_BOARD_WIDTH || destination.y < 1 || destination.y > TD_BOARD_HEIGHT)
            return td_fail(error, "Name a destination square as X,Y.");
    }
    memcpy(id, target, length);
    id[length] = '\0';
    if (!td_valid_id(id)) return td_fail(error, "Name an object ID from the scene.");
    bool found, lit, magical;
    if (!scene_light(db, state->location_id, &found, &lit, &magical, NULL, 0, error)) return false;
    TdProp prop;
    if (!load_prop(db, state->location_id, id, lit || td_vision_in_dark(td_vision(state, NULL), magical, 0), &prop, error)) return false;
    if (!prop.view.id[0]) {
        if (action != EXAMINE) {
            TdTargetRef ref = {.kind = TD_TARGET_PROP};
            snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
            snprintf(ref.id, sizeof ref.id, "%s", id);
            td_error_set_target_candidate(error, &ref, TD_TARGET_REJECT_NOT_FOUND);
            return td_fail(error, "There is no visible object with ID '%s' here.", id);
        }
        snprintf(dice->result->message, sizeof dice->result->message,
                 "You see no object called '%s' here.", id);
        return true;
    }
    TdPropTargetCheck interaction;
    if (!td_prop_interaction_check(&prop.view, encounter, action == EXAMINE, &interaction, error)) return false;
    if (!interaction.eligible) {
        TdTargetRef ref = {.kind = TD_TARGET_PROP};
        snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
        snprintf(ref.id, sizeof ref.id, "%s", id);
        td_error_set_target_candidate(error, &ref, interaction.rejection);
        if (interaction.rejection == TD_TARGET_REJECT_BROKEN)
            return td_fail(error, "%s is broken.", prop.view.name);
        if (encounter)
            return td_fail(error, "Get within 5 feet and line of effect before using that object.");
        return td_fail(error, "Approach %s before using that object.", prop.view.area);
    }

    if (action == HAUL || action == SHIFT) {
        TdProp anchor;
        if (action == HAUL) {
            char anchor_id[TD_MAX_ACTOR_ID + 1];
            size_t anchor_len = word - length - 1;
            if (anchor_len >= sizeof anchor_id) return td_fail(error, "Name a separate tackle.");
            memcpy(anchor_id, target + length + 1, anchor_len);
            anchor_id[anchor_len] = '\0';
            if (!td_valid_id(anchor_id) || !strcmp(anchor_id, id)) return td_fail(error, "Name a separate tackle.");
            if (!load_prop(db, state->location_id, anchor_id, lit || td_vision_in_dark(td_vision(state, NULL), magical, 0), &anchor, error)) return false;
            if (!anchor.view.id[0]) return td_fail(error, "There is no visible tackle with ID '%s' here.", anchor_id);
            if (!anchor.view.reachable) return td_fail(error, "The tackle must be in reach.");
        }
        return shift(campaign, state, &prop, action == HAUL ? &anchor : NULL, destination, dice, error);
    }
    if (action == EXAMINE) {
        if (!realize(db, state, &prop, dice, error)) return false;
        snprintf(dice->result->message, sizeof dice->result->message, "%s", prop.description);
        if (prop.pounds) {
            size_t used = strlen(dice->result->message);
            snprintf(dice->result->message + used, sizeof dice->result->message - used,
                     " It weighs %.2f lb.", prop.pounds);
        }
        return true;
    }
    if (action == DOUSE) {
        if (!prop.view.lit) return td_fail(error, "That object has no flame to put out.");
        if (!realize(db, state, &prop, dice, error) || !douse(db, state, &prop, dice, error)) return false;
        snprintf(dice->result->message, sizeof dice->result->message, "You put out %s.", prop.view.name);
    } else {
        if (!prop.view.water_control || prop.view.water_open)
            return td_fail(error, "That object has no closed water control to open.");
        TdProp downstream;
        if (!load_prop(db, state->location_id, prop.water_target, true, &downstream, error)) return false;
        if (!downstream.view.id[0]) return td_fail(error, "The water control's destination is missing.");
        if (!realize(db, state, &prop, dice, error)
            || !change_prop(db, state, &prop, PROP_UPDATE("water_open=1"), "water-opened", true, dice, error)
            || (!downstream.view.wet && !change_prop(db, state, &downstream, PROP_UPDATE("wet=1"), "object-wet", false, dice, error))
            || (downstream.view.lit && !douse(db, state, &downstream, dice, error))) return false;
        snprintf(dice->result->message, sizeof dice->result->message,
                 "You open %s. Water reaches %s%s.", prop.view.name, downstream.view.name,
                 downstream.view.lit ? " and puts out the flame" : "");
    }
    if (encounter) return td_scene_refresh_light(db, state->location_id, encounter, error);
    state->seconds += 6;
    return true;
}
