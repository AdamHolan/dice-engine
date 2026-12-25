#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Created before older migrations that may read the tactical board. */
bool td_scene_map_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE scene_map (location TEXT PRIMARY KEY REFERENCES scene(location) ON DELETE CASCADE,"
        " id TEXT NOT NULL UNIQUE, revision INTEGER NOT NULL CHECK(revision>0),"
        " start_area TEXT NOT NULL, current_area TEXT NOT NULL, current_x INTEGER, current_y INTEGER, tactical INTEGER NOT NULL,"
        " draft TEXT NOT NULL, FOREIGN KEY(location,start_area) REFERENCES scene_area(location,id)"
        " DEFERRABLE INITIALLY DEFERRED, FOREIGN KEY(location,current_area) REFERENCES scene_area(location,id)"
        " DEFERRABLE INITIALLY DEFERRED);"
        "CREATE TABLE scene_area(location TEXT NOT NULL REFERENCES scene_map(location) ON DELETE CASCADE,"
        " id TEXT NOT NULL, name TEXT NOT NULL, x INTEGER NOT NULL, y INTEGER NOT NULL,"
        " w INTEGER NOT NULL, h INTEGER NOT NULL, PRIMARY KEY(location,id));"
        "CREATE TABLE scene_link(location TEXT NOT NULL REFERENCES scene_map(location) ON DELETE CASCADE,"
        " a TEXT NOT NULL, b TEXT NOT NULL, blocker TEXT, CHECK(a<b), PRIMARY KEY(location,a,b),"
        " FOREIGN KEY(location,a) REFERENCES scene_area(location,id), FOREIGN KEY(location,b) REFERENCES scene_area(location,id),"
        " FOREIGN KEY(location,blocker) REFERENCES scene_prop(location,id));"
        "CREATE TABLE scene_entrance(location TEXT NOT NULL REFERENCES scene_map(location) ON DELETE CASCADE,"
        " destination TEXT NOT NULL REFERENCES world_record(id), area TEXT NOT NULL, x INTEGER, y INTEGER,"
        " PRIMARY KEY(location,destination), UNIQUE(location,x,y), FOREIGN KEY(location,area) REFERENCES scene_area(location,id));"
        "CREATE TABLE scene_placement(location TEXT NOT NULL REFERENCES scene_map(location) ON DELETE CASCADE,"
        " prop TEXT NOT NULL, area TEXT NOT NULL, x INTEGER, y INTEGER, PRIMARY KEY(location,prop),"
        " FOREIGN KEY(location,area) REFERENCES scene_area(location,id),"
        " FOREIGN KEY(location,prop) REFERENCES scene_prop(location,id));"
        "CREATE TABLE scene_feature(location TEXT NOT NULL REFERENCES scene_map(location) ON DELETE CASCADE,"
        " id TEXT NOT NULL, x INTEGER NOT NULL, y INTEGER NOT NULL, kind INTEGER NOT NULL CHECK(kind IN (1,2)),"
        " PRIMARY KEY(location,id), UNIQUE(location,x,y));", error);
}

bool td_scene_positions_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS scene_prop_position (location TEXT NOT NULL, prop TEXT NOT NULL,"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " PRIMARY KEY(location,prop), UNIQUE(location,x,y),"
        " FOREIGN KEY(location,prop) REFERENCES scene_placement(location,prop) ON DELETE CASCADE);", error);
}

/* A legacy moved prop has no recorded destination. Keep the original passage open
 * and leave its square unset until an explicit placement. */
#define LIVE_X "CASE WHEN live.prop IS NOT NULL THEN live.x WHEN NOT (m.tactical AND obj.moved) THEN p.x END"
#define LIVE_Y "CASE WHEN live.prop IS NOT NULL THEN live.y WHEN NOT (m.tactical AND obj.moved) THEN p.y END"
#define LIVE_PLACEMENTS " FROM scene_placement p JOIN scene_map m ON p.location=m.location" \
    " JOIN scene_prop obj ON obj.location=p.location AND obj.id=p.prop" \
    " LEFT JOIN scene_prop_position live ON live.location=p.location AND live.prop=p.prop" \
    " LEFT JOIN scene_prop_damage damage ON damage.location=p.location AND damage.prop=p.prop"

#define LINK_BLOCKER " LEFT JOIN scene_prop p ON p.location=l.location AND p.id=l.blocker" \
    " LEFT JOIN scene_prop_damage d ON d.location=l.location AND d.prop=l.blocker"
#define LINK_OPEN " (l.blocker IS NULL OR p.moved OR d.hp=0)"

static bool check(sqlite3 *db, const char *sql, const char *document, const char *location,
                  const char *message, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, document);
    if (sqlite3_bind_parameter_count(statement) > 1) td_bind_text(statement, 2, location);
    int row = sqlite3_step(statement);
    bool ok = row == SQLITE_ROW && sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    if (row != SQLITE_ROW) return td_fail(error, "Could not validate the map: %s", sqlite3_errmsg(db));
    return ok || td_fail(error, "%s", message);
}

static bool insert(sqlite3 *db, const char *sql, const char *document, const char *location, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, document);
    td_bind_text(statement, 2, location);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool validate_ids(sqlite3 *db, const char *location, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT id FROM scene_map WHERE location=?1 UNION ALL"
        " SELECT id FROM scene_area WHERE location=?1 UNION ALL SELECT id FROM scene_feature WHERE location=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    int row;
    bool ok = true;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *id = td_column_text(statement, 0);
        if (!td_valid_id(id) || strlen(id) != (size_t)sqlite3_column_bytes(statement, 0)) {
            ok = td_fail(error, "Scene, area and terrain feature IDs must be valid identifiers.");
            break;
        }
    }
    sqlite3_finalize(statement);
    return ok && (row == SQLITE_DONE || td_fail(error, "Could not validate map IDs."));
}

/* All of these steps share the preparation transaction with the scene and its props. */
bool td_scene_map_prepare(sqlite3 *db, const char *location, const char *document, const char *patch, TdError *error)
{
    const char *header =
        "SELECT json_type(?1,'$.schema_version')='integer' AND json_extract(?1,'$.schema_version')=1"
        " AND json_type(?1,'$.scene_id')='text' AND json_type(?1,'$.revision')='integer'"
        " AND json_extract(?1,'$.revision') BETWEEN 1 AND 2147483647"
        " AND (json_type(?1,'$.layout.magical_darkness') IS NULL OR"
        " json_type(?1,'$.layout.magical_darkness') IN ('true','false'))"
        " AND json_type(?1,'$.layout')='object' AND json_type(?1,'$.layout.start_area')='text'"
        " AND json_type(?1,'$.layout.areas')='array' AND json_array_length(?1,'$.layout.areas') BETWEEN 1 AND 16"
        " AND json_type(?1,'$.layout.links')='array' AND json_array_length(?1,'$.layout.links')<=40"
        " AND json_type(?1,'$.layout.entrances')='array' AND json_array_length(?1,'$.layout.entrances')<=8"
        " AND json_type(?1,'$.layout.placements')='array' AND json_array_length(?1,'$.layout.placements')<=12"
        " AND (json_type(?1,'$.layout.services') IS NULL OR (json_type(?1,'$.layout.services')='array'"
        " AND json_array_length(?1,'$.layout.services')<=16))"
        " AND (json_type(?1,'$.layout.tactical') IS NULL OR (json_type(?1,'$.layout.tactical')='object'"
        " AND json_type(?1,'$.layout.tactical.width')='integer' AND json_type(?1,'$.layout.tactical.height')='integer'"
        " AND json_type(?1,'$.layout.tactical.feet_per_square')='integer'"
        " AND json_extract(?1,'$.layout.tactical.width')=15 AND json_extract(?1,'$.layout.tactical.height')=9"
        " AND json_extract(?1,'$.layout.tactical.feet_per_square')=5"
        " AND json_type(?1,'$.layout.tactical.features')='array'"
        " AND json_array_length(?1,'$.layout.tactical.features')<=135))";
    if (!check(db, header, document, location, "Invalid mapped scene version, revision, or layout.", error)) return false;

    const char *fields =
        "WITH fields AS (SELECT key,parent,rtrim(path,'0123456789]') AS scope FROM json_tree(?1) WHERE typeof(key)='text')"
        " SELECT NOT EXISTS(SELECT 1 FROM fields GROUP BY parent,key HAVING count(*)>1)"
        " AND NOT EXISTS(SELECT 1 FROM fields WHERE CASE scope"
        " WHEN '$.layout' THEN key NOT IN ('magical_darkness','start_area','areas','links','entrances','placements','tactical','services','discoveries')"
        " WHEN '$.layout.discoveries[' THEN key NOT IN ('object','dc','detail','lot','coins','unitCp','taxPercent','collector')"
        " WHEN '$.layout.services[' THEN key NOT IN ('id','name','area','priceCp','validSeconds','untilHour','capacity')"
        " WHEN '$.layout.areas[' THEN key NOT IN ('id','name','x','y','width','height')"
        " WHEN '$.layout.links[' THEN key NOT IN ('from','to','blocked_by')"
        " WHEN '$.layout.entrances[' THEN key NOT IN ('destination','area','x','y')"
        " WHEN '$.layout.placements[' THEN key NOT IN ('object','area','x','y')"
        " WHEN '$.layout.tactical' THEN key NOT IN ('width','height','feet_per_square','features')"
        " WHEN '$.layout.tactical.features[' THEN key NOT IN ('id','kind','x','y') ELSE 0 END)";
    if (!check(db, fields, document, location, "Mapped scene contains an unsupported or duplicate field.", error)) return false;

    const char *geometry =
        "SELECT NOT EXISTS (SELECT 1 FROM json_each(?1,'$.layout.areas') WHERE type<>'object' OR NOT COALESCE(("
        " json_type(value,'$.id')='text' AND json_type(value,'$.name')='text'"
        " AND length(CAST(value->>'$.name' AS BLOB)) BETWEEN 1 AND 127 AND instr(value->>'$.name',char(0))=0"
        " AND json_type(value,'$.x')='integer' AND json_type(value,'$.y')='integer'"
        " AND json_type(value,'$.width')='integer' AND json_type(value,'$.height')='integer'"
        " AND value->>'$.x' BETWEEN 1 AND 15 AND value->>'$.y' BETWEEN 1 AND 9"
        " AND value->>'$.width' BETWEEN 1 AND 15 AND value->>'$.height' BETWEEN 1 AND 9"
        " AND (value->>'$.x')+(value->>'$.width')<=16 AND (value->>'$.y')+(value->>'$.height')<=10),0))";
    if (!check(db, geometry, document, location, "Map areas need IDs, names, and rectangles inside the layout.", error))
        return false;
    // A non-tactical map is an area diagram. Check its bounding box, leaving
    // the curved boundary and visual treatment to scene preparation.
    if (!strcmp(location, TD_POCKET_ID)
        && !check(db, "WITH limits AS (SELECT body->>'$.interior.maxAreaSpan' AS span"
                  " FROM world_record WHERE id=?2)"
                  " SELECT json_type(?1,'$.layout.tactical') IS NULL"
                  " AND max((value->>'$.x') + (value->>'$.width')) - min(value->>'$.x') <= span"
                  " AND max((value->>'$.y') + (value->>'$.height')) - min(value->>'$.y') <= span"
                  " FROM limits,json_each(?1,'$.layout.areas')", document, location,
                  "Use a non-tactical interior within an eight by eight area diagram.", error)) return false;
    const char *insert_map = "INSERT INTO scene_map SELECT ?2,?1->>'$.scene_id',?1->>'$.revision',"
        " ?1->>'$.layout.start_area',?1->>'$.layout.start_area',NULL,NULL,json_type(?1,'$.layout.tactical') IS NOT NULL,?1";
    const char *delta = patch ? patch : document;
    if (!insert(db, patch ? "UPDATE scene_map SET draft=?1 WHERE location=?2" : insert_map, document, location, error)
        || !insert(db, "INSERT INTO scene_area SELECT ?2,value->>'$.id',value->>'$.name',value->>'$.x',"
                        " value->>'$.y',value->>'$.width',value->>'$.height' FROM json_each(?1,'$.layout.areas')",
                   delta, location, error)) return false;

    const char *overlaps = "SELECT NOT EXISTS(SELECT 1 FROM scene_area a JOIN scene_area b"
        " ON a.location=b.location AND a.id<b.id AND a.x<b.x+b.w AND b.x<a.x+a.w AND a.y<b.y+b.h AND b.y<a.y+a.h"
        " WHERE a.location=?2)";
    if (!check(db, overlaps, document, location, "Map areas overlap.", error)) return false;

    const char *references =
        "SELECT NOT EXISTS(SELECT 1 FROM json_each(?1,'$.layout.links') WHERE type<>'object' OR NOT COALESCE("
        " json_type(value,'$.from')='text' AND json_type(value,'$.to')='text'"
        " AND (json_type(value,'$.blocked_by') IS NULL OR json_type(value,'$.blocked_by')='text'),0))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.layout.placements') WHERE type<>'object' OR NOT COALESCE("
        " json_type(value,'$.object')='text' AND json_type(value,'$.area')='text'"
        " AND ((json_type(value,'$.x') IS NULL AND json_type(value,'$.y') IS NULL) OR"
        " (json_type(value,'$.x')='integer' AND json_type(value,'$.y')='integer')),0))"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.layout.entrances') WHERE type<>'object' OR NOT COALESCE("
        " json_type(value,'$.destination')='text' AND json_type(value,'$.area')='text'"
        " AND ((json_type(value,'$.x') IS NULL AND json_type(value,'$.y') IS NULL) OR"
        " (json_type(value,'$.x')='integer' AND json_type(value,'$.y')='integer')),0))";
    if (!check(db, references, document, location, "Map links, placements, and entrances need valid references and coordinates.", error))
        return false;
    if (!insert(db, "INSERT INTO scene_link SELECT ?2,min(value->>'$.from',value->>'$.to'),"
                    " max(value->>'$.from',value->>'$.to'),value->>'$.blocked_by' FROM json_each(?1,'$.layout.links')",
                delta, location, error)
        || !insert(db, "INSERT INTO scene_placement SELECT ?2,value->>'$.object',value->>'$.area',"
                       " value->>'$.x',value->>'$.y' FROM json_each(?1,'$.layout.placements')", delta, location, error)
        || !insert(db, "INSERT INTO scene_entrance SELECT ?2,(SELECT w.id FROM world_record w WHERE w.kind='location'"
                       " AND w.title=e.value->>'$.destination' COLLATE NOCASE),e.value->>'$.area',"
                       " e.value->>'$.x',e.value->>'$.y' FROM json_each(?1,'$.layout.entrances') e",
                   delta, location, error)) return false;

    const char *coverage =
        "SELECT (SELECT count(*) FROM scene_placement WHERE location=?2)=(SELECT count(*) FROM scene_prop WHERE location=?2)"
        " AND (SELECT count(*) FROM scene_entrance WHERE location=?2)="
        " (SELECT COALESCE(json_array_length(body,'$.connections'),0) FROM world_record WHERE id=?2)"
        " AND NOT EXISTS(SELECT 1 FROM scene_entrance e WHERE e.location=?2 AND NOT EXISTS"
        " (SELECT 1 FROM world_record w,json_each(w.body,'$.connections') j JOIN world_record d ON d.title=j.value"
        " WHERE w.id=?2 AND d.id=e.destination))";
    if (!check(db, coverage, document, location, "Place every prop and provide one entrance for each existing route.", error))
        return false;

    /* Concealed details stay in the pinned draft, separate from public props. */
    /* json_each returns unquoted strings. Guard both field reads and the
       duplicate check so evaluation order cannot turn them into JSON inputs. */
    const char *discoveries =
        "SELECT json_type(?1,'$.layout.discoveries') IS NULL OR ("
        " json_type(?1,'$.layout.discoveries')='array'"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.layout.discoveries') d"
        " WHERE CASE WHEN d.type<>'object' THEN 1 ELSE NOT coalesce(("
        " json_type(d.value,'$.object')='text' AND json_type(d.value,'$.dc')='integer'"
        " AND d.value->>'$.dc' BETWEEN 1 AND 30 AND json_type(d.value,'$.detail')='text'"
        " AND length(CAST(trim(d.value->>'$.detail') AS BLOB))>0"
        " AND length(CAST(d.value->>'$.detail' AS BLOB))<=255 AND instr(d.value->>'$.detail',char(0))=0"
        " AND EXISTS(SELECT 1 FROM scene_placement p WHERE p.location=?2 AND p.prop=d.value->>'$.object')),0) END)"
        " AND NOT EXISTS(SELECT 1 FROM json_each(?1,'$.layout.discoveries')"
        " GROUP BY CASE WHEN type='object' THEN value->>'$.object' END HAVING count(*)>1))";
    if (!check(db, discoveries, document, location, "Invalid or duplicate discovery on a placed object.", error))
        return false;

    const char *blockers =
        "SELECT NOT EXISTS(SELECT 1 FROM scene_link l JOIN scene_prop p ON p.location=l.location AND p.id=l.blocker"
        " JOIN scene_placement o ON o.location=p.location AND o.prop=p.id WHERE l.location=?2"
        " AND (o.area NOT IN (l.a,l.b) OR p.pounds<=0))"
        " AND NOT EXISTS(SELECT 1 FROM scene_prop p JOIN scene_placement o ON o.location=p.location AND o.prop=p.id"
        " JOIN scene_entrance e ON e.location=p.location AND e.destination=p.exit_id"
        " WHERE p.location=?2 AND (o.area<>e.area OR p.pounds<=0))";
    if (!check(db, blockers, document, location, "Blockers must be movable and placed beside their passage or exit.", error))
        return false;

    const char *coordinates =
        "SELECT NOT EXISTS(SELECT 1 FROM (SELECT area,x,y FROM scene_placement WHERE location=?2 UNION ALL"
        " SELECT area,x,y FROM scene_entrance WHERE location=?2) p JOIN scene_area a ON a.location=?2 AND a.id=p.area"
        " WHERE (p.x IS NULL AND json_type(?1,'$.layout.tactical') IS NOT NULL) OR"
        " (p.x IS NOT NULL AND (p.x<a.x OR p.x>=a.x+a.w OR p.y<a.y OR p.y>=a.y+a.h)))";
    if (!check(db, coordinates, document, location, "Placements must lie in their area. Tactical placements need squares.", error))
        return false;

    const char *features =
        "SELECT NOT EXISTS(SELECT 1 FROM json_each(?1,'$.layout.tactical.features') WHERE type<>'object'"
        " OR NOT COALESCE(json_type(value,'$.id')='text' AND json_type(value,'$.x')='integer'"
        " AND json_type(value,'$.y')='integer' AND value->>'$.x' BETWEEN 1 AND 15 AND value->>'$.y' BETWEEN 1 AND 9"
        " AND value->>'$.kind' IN ('wall','cover'),0))";
    if (!check(db, features, document, location, "Tactical features need IDs and on-board wall or cover squares.", error)
        || !insert(db, "INSERT INTO scene_feature SELECT ?2,value->>'$.id',value->>'$.x',value->>'$.y',"
                       " CASE value->>'$.kind' WHEN 'wall' THEN 2 ELSE 1 END FROM json_each(?1,'$.layout.tactical.features')",
                   delta, location, error)) return false;

    const char *clear_squares =
        "SELECT NOT EXISTS(SELECT 1 FROM scene_feature f WHERE f.location=?2 AND ("
        " NOT EXISTS(SELECT 1 FROM scene_area a WHERE a.location=?2 AND f.x>=a.x AND f.x<a.x+a.w"
        " AND f.y>=a.y AND f.y<a.y+a.h)"
        " OR EXISTS(SELECT 1 FROM scene_entrance e WHERE e.location=?2 AND e.x=f.x AND e.y=f.y)"
        " OR EXISTS(SELECT 1 FROM scene_placement p WHERE p.location=?2 AND p.x=f.x AND p.y=f.y AND f.kind=2)))"
        " AND (json_type(?1,'$.layout.tactical') IS NULL OR NOT EXISTS"
        " (SELECT 1 FROM battlefield_terrain WHERE location_id=?2))";
    if (!check(db, clear_squares, document, location,
               "Tactical entrances must be open, objects must avoid walls, features need an area, and legacy overrides must be clear.", error)
        || !validate_ids(db, location, error)) return false;

    const char *passages =
        "WITH RECURSIVE"
        " xs(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM xs WHERE x<15),"
        " ys(y) AS (VALUES(1) UNION ALL SELECT y+1 FROM ys WHERE y<9),"
        " open(area,x,y) AS (SELECT a.id,xs.x,ys.y FROM scene_area a,xs,ys"
        " WHERE a.location=?2 AND xs.x>=a.x AND xs.x<a.x+a.w AND ys.y>=a.y AND ys.y<a.y+a.h"
        " AND NOT EXISTS (SELECT 1 FROM scene_feature f WHERE f.location=?2 AND f.x=xs.x AND f.y=ys.y)),"
        " seeds(area,cell) AS (SELECT area,min((y-1)*15+x-1) FROM open GROUP BY area),"
        " walk(area,x,y) AS (SELECT area,cell%15+1,cell/15+1 FROM seeds UNION"
        " SELECT o.area,o.x,o.y FROM open o JOIN walk w ON o.area=w.area AND abs(o.x-w.x)+abs(o.y-w.y)=1)"
        " SELECT json_type(?1,'$.layout.tactical') IS NULL OR ("
        " (SELECT count(*) FROM seeds)=(SELECT count(*) FROM scene_area WHERE location=?2)"
        " AND (SELECT count(*) FROM walk)=(SELECT count(*) FROM open)"
        " AND NOT EXISTS (SELECT 1 FROM scene_link l WHERE l.location=?2 AND NOT EXISTS"
        " (SELECT 1 FROM open a JOIN open b ON abs(a.x-b.x)+abs(a.y-b.y)=1 WHERE a.area=l.a AND b.area=l.b)))";
    return check(db, passages, document, location, "Tactical areas and links need connected open squares.", error);
}

bool td_scene_arrive(sqlite3 *db, const char *location, const char *from, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE scene_map SET current_area=COALESCE("
        " (SELECT area FROM scene_entrance WHERE location=?1 AND destination=?2),start_area),"
        " (current_x,current_y)=(SELECT x,y FROM scene_entrance WHERE location=?1 AND destination=?2)"
        " WHERE location=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    td_bind_text(statement, 2, from);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_scene_depart(sqlite3 *db, const char *from, const char *to, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT m.current_area=e.area FROM scene_map m JOIN scene_entrance e ON e.location=m.location"
                     " WHERE m.location=?1 AND e.destination=?2";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, from);
    td_bind_text(statement, 2, to);
    int row = sqlite3_step(statement);
    bool ok = row == SQLITE_DONE || (row == SQLITE_ROW && sqlite3_column_int(statement, 0));
    if (!ok) td_fail(error, "Approach the area with that exit first.");
    sqlite3_finalize(statement);
    return ok && td_scene_route(db, from, to, error);
}

bool td_scene_map_prop(sqlite3 *db, const char *location, TdScenePropView *prop, TdError *error)
{
    prop->reachable = true;
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT p.area," LIVE_X "," LIVE_Y ",m.current_area=p.area"
                     LIVE_PLACEMENTS " WHERE p.location=?1 AND p.prop=?2";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    td_bind_text(statement, 2, prop->id);
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) {
        snprintf(prop->area, sizeof prop->area, "%s", td_column_text(statement, 0));
        prop->x = sqlite3_column_int(statement, 1);
        prop->y = sqlite3_column_int(statement, 2);
        prop->reachable = sqlite3_column_int(statement, 3) != 0;
    }
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || row == SQLITE_DONE || td_fail(error, "Could not read the object's placement.");
}

bool td_scene_shift_destination(sqlite3 *db, const char *location, const TdScenePropView *prop,
                                TdSquare *destination, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *area = "SELECT a.x,a.y,a.w,a.h FROM scene_area a JOIN scene_map m USING(location)"
                      " WHERE a.location=?1 AND a.id=?2 AND m.tactical";
    if (!td_prepare(db, &row, area, error)) return false;
    td_bind_text(row, 1, location);
    td_bind_text(row, 2, prop->area);
    int status = sqlite3_step(row);
    if (status != SQLITE_ROW) {
        sqlite3_finalize(row);
        if (status != SQLITE_DONE) return td_fail(error, "Could not read the object's tactical area.");
        if (destination->x) return td_fail(error, "A square destination needs a tactical map.");
        return !prop->moved || td_fail(error, "That object has already been shifted here.");
    }
    int left = sqlite3_column_int(row, 0), top = sqlite3_column_int(row, 1);
    int width = sqlite3_column_int(row, 2), height = sqlite3_column_int(row, 3);
    sqlite3_finalize(row);
    if (!prop->x && !destination->x)
        return td_fail(error, "Name a destination square for this previously shifted object.");

    TdEncounter board = {0};
    if (!td_load_terrain(db, location, &board, error)) return false;
    const char *occupied = "SELECT " LIVE_X "," LIVE_Y LIVE_PLACEMENTS
        " WHERE p.location=?1 AND p.prop<>?2 AND COALESCE(damage.hp,1)>0 UNION ALL"
        " SELECT x,y FROM scene_entrance WHERE location=?1 UNION ALL"
        " SELECT current_x,current_y FROM scene_map WHERE location=?1";
    if (!td_prepare(db, &row, occupied, error)) return false;
    td_bind_text(row, 1, location);
    td_bind_text(row, 2, prop->id);
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int x = sqlite3_column_int(row, 0), y = sqlite3_column_int(row, 1);
        if (x > 0 && y > 0) board.terrain[y - 1][x - 1] = TD_COVER;
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not read occupied scene squares.");

    for (int y = top; y < top + height; ++y) {
        for (int x = left; x < left + width; ++x) {
            if (destination->x && (x != destination->x || y != destination->y)) continue;
            if (prop->x && abs(x - prop->x) + abs(y - prop->y) != 1) continue;
            if (board.terrain[y - 1][x - 1] != TD_OPEN) continue;
            *destination = (TdSquare){x, y};
            return true;
        }
    }
    return td_fail(error, "Choose an open %ssquare in the same area, clear of props and entrances.",
                   prop->x ? "adjacent " : "");
}

bool td_scene_store_position(sqlite3 *db, const char *location, const TdScenePropView *prop,
                             TdSquare destination, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql = "INSERT INTO scene_prop_position(location,prop,x,y) VALUES(?1,?2,?3,?4)"
                      " ON CONFLICT(location,prop) DO UPDATE SET x=excluded.x,y=excluded.y";
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, location);
    td_bind_text(row, 2, prop->id);
    sqlite3_bind_int(row, 3, destination.x);
    sqlite3_bind_int(row, 4, destination.y);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    if (!ok) return false;
    const char *moved = "UPDATE scene_prop SET moved=NOT EXISTS(SELECT 1 FROM scene_placement"
                        " WHERE location=?1 AND prop=?2 AND x=?3 AND y=?4) WHERE location=?1 AND id=?2";
    if (!td_prepare(db, &row, moved, error)) return false;
    td_bind_text(row, 1, location);
    td_bind_text(row, 2, prop->id);
    sqlite3_bind_int(row, 3, destination.x);
    sqlite3_bind_int(row, 4, destination.y);
    ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}

/* Tactical area numbers use the same ID order as the terrain loader.
 * On an abstract map the centers locate the departure edge of the local board. */
bool td_scene_passage(sqlite3 *db, const char *location, const char *area,
                      int *index, int *dx, int *dy, TdError *error)
{
    sqlite3_stmt *q = NULL;
    const char *sql =
        "WITH areas AS (SELECT *, row_number() OVER (ORDER BY id) idx FROM scene_area WHERE location=?1)"
        " SELECT CASE WHEN m.tactical THEN dest.idx ELSE 0 END,"
        " 2*(dest.x-src.x)+dest.w-src.w,2*(dest.y-src.y)+dest.h-src.h"
        " FROM scene_map m JOIN areas src ON src.id=m.current_area JOIN areas dest ON dest.id=?2"
        " JOIN scene_link l ON l.location=m.location AND l.a=min(src.id,dest.id) AND l.b=max(src.id,dest.id)"
        LINK_BLOCKER " WHERE m.location=?1 AND" LINK_OPEN;
    if (!td_prepare(db,&q,sql,error)) return false;
    td_bind_text(q,1,location);
    td_bind_text(q,2,area);
    int rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        *index = sqlite3_column_int(q,0);
        *dx = sqlite3_column_int(q,1);
        *dy = sqlite3_column_int(q,2);
    }
    sqlite3_finalize(q);
    return rc == SQLITE_ROW || td_fail(error,"No open passage to that area.");
}

bool td_scene_approach(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *area = dice->command->target;
    if (!td_valid_id(area)) return td_fail(error, "Name an area ID from the local map.");
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "UPDATE scene_map AS m SET current_area=?2,current_x=NULL,current_y=NULL WHERE location=?1 AND EXISTS"
        " (SELECT 1 FROM scene_link l" LINK_BLOCKER
        " WHERE l.location=m.location AND l.a=min(m.current_area,?2) AND l.b=max(m.current_area,?2)"
        " AND" LINK_OPEN ")";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state->location_id);
    td_bind_text(statement, 2, area);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "That area is not accessible from here."));
    sqlite3_finalize(statement);
    if (!ok) return false;
    snprintf(dice->result->message, sizeof dice->result->message, "You move into %s.", area);
    snprintf(dice->scene_events, sizeof dice->scene_events, "{\"type\":\"area-entered\",\"area\":\"%s\"}", area);
    return true;
}

bool td_scene_map_view(sqlite3 *db, const char *location, TdGameView *view, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *header = "SELECT id,revision,current_area,tactical FROM scene_map WHERE location=?1";
    if (!td_prepare(db, &row, header, error)) return false;
    td_bind_text(row, 1, location);
    int status = sqlite3_step(row);
    if (status == SQLITE_ROW) {
        snprintf(view->scene_id, sizeof view->scene_id, "%s", td_column_text(row, 0));
        view->scene_revision = sqlite3_column_int(row, 1);
        snprintf(view->scene_area, sizeof view->scene_area, "%s", td_column_text(row, 2));
        view->scene_tactical = sqlite3_column_int(row, 3) != 0;
    }
    sqlite3_finalize(row);
    if (status == SQLITE_DONE) return true;
    if (status != SQLITE_ROW) return td_fail(error, "Could not read the prepared map.");
    const char *areas = "SELECT a.id,a.name,a.x,a.y,a.w,a.h,EXISTS"
        " (SELECT 1 FROM scene_link l" LINK_BLOCKER
        " WHERE l.location=a.location AND l.a=min(?2,a.id) AND l.b=max(?2,a.id)"
        " AND" LINK_OPEN ") FROM scene_area a WHERE a.location=?1 ORDER BY a.id";
    if (!td_prepare(db, &row, areas, error)) return false;
    td_bind_text(row, 1, location);
    td_bind_text(row, 2, view->scene_area);
    while ((status = sqlite3_step(row)) == SQLITE_ROW && view->area_count < TD_SCENE_AREAS_MAX) {
        TdSceneAreaView *area = &view->areas[view->area_count++];
        snprintf(area->id, sizeof area->id, "%s", td_column_text(row, 0));
        snprintf(area->name, sizeof area->name, "%s", td_column_text(row, 1));
        area->x = sqlite3_column_int(row, 2);
        area->y = sqlite3_column_int(row, 3);
        area->width = sqlite3_column_int(row, 4);
        area->height = sqlite3_column_int(row, 5);
        area->reachable = sqlite3_column_int(row, 6) != 0 || !strcmp(area->id, view->scene_area);
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not read the map areas.");
    const char *entries = "SELECT w.title,e.area,e.x,e.y FROM scene_entrance e JOIN world_record w ON w.id=e.destination"
                          " WHERE e.location=?1 ORDER BY w.title";
    if (!td_prepare(db, &row, entries, error)) return false;
    td_bind_text(row, 1, location);
    while ((status = sqlite3_step(row)) == SQLITE_ROW && view->entrance_count < TD_SCENE_ENTRANCES_MAX) {
        TdSceneEntranceView *entry = &view->entrances[view->entrance_count++];
        snprintf(entry->destination, sizeof entry->destination, "%s", td_column_text(row, 0));
        snprintf(entry->area, sizeof entry->area, "%s", td_column_text(row, 1));
        entry->x = sqlite3_column_int(row, 2);
        entry->y = sqlite3_column_int(row, 3);
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not read the map entrances.");
    if (view->scene_tactical && !view->in_combat) {
        TdEncounter board = {0};
        if (!td_load_terrain(db, location, &board, error)) return false;
        for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
            for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
                int tile = board.terrain[y][x];
                view->terrain[y][x] = tile == TD_WALL ? '#' : tile == TD_COVER ? 'o' : '.';
            }
        }
    }
    return true;
}

bool td_game_scene_draft(TdCampaign *campaign, const char *key, char *draft, size_t size, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *row = NULL;
    const char *sql = "WITH matches AS (SELECT m.draft,CASE WHEN m.id=?1 THEN 1 WHEN m.location=?1 THEN 2"
                      " ELSE 3 END AS priority FROM scene_map m JOIN world_record w ON w.id=m.location"
                      " WHERE m.id=?1 OR m.location=?1 OR w.title=?1 COLLATE NOCASE)"
                      " SELECT draft FROM matches WHERE priority=(SELECT min(priority) FROM matches)";
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, key);
    int status = sqlite3_step(row);
    bool ok = false;
    if (status == SQLITE_ROW) {
        int length = snprintf(draft, size, "%s", td_column_text(row, 0));
        ok = length >= 0 && (size_t)length < size && sqlite3_step(row) == SQLITE_DONE;
    }
    sqlite3_finalize(row);
    return ok || td_fail(error, "Expected one saved map draft for '%s'.", key);
}

bool td_scene_spawn_point(sqlite3 *db, const char *location, const TdEncounter *encounter,
                          int *x, int *y, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql = "SELECT a.x,a.y,a.w,a.h,m.current_x,m.current_y FROM scene_map m JOIN scene_area a"
                      " ON a.location=m.location AND a.id=m.current_area WHERE m.location=?1 AND m.tactical";
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, location);
    int status = sqlite3_step(row);
    if (status == SQLITE_ROW) {
        int left = sqlite3_column_int(row, 0), top = sqlite3_column_int(row, 1);
        int width = sqlite3_column_int(row, 2), height = sqlite3_column_int(row, 3);
        *x = sqlite3_column_int(row, 4);
        *y = sqlite3_column_int(row, 5);
        bool found = *x >= left && *x < left + width && *y >= top && *y < top + height
            && encounter->terrain[*y - 1][*x - 1] == TD_OPEN;
        for (int yy = top; yy < top + height && !found; ++yy) {
            for (int xx = left; xx < left + width && !found; ++xx) {
                if (encounter->terrain[yy - 1][xx - 1] == TD_OPEN) {
                    *x = xx;
                    *y = yy;
                    found = true;
                }
            }
        }
        sqlite3_finalize(row);
        return found || td_fail(error, "The current area has no open starting square.");
    }
    sqlite3_finalize(row);
    return status == SQLITE_DONE || td_fail(error, "Could not read the encounter's starting area.");
}

bool td_scene_overlay(sqlite3 *db, const char *location, TdEncounter *encounter, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *areas = "SELECT a.x,a.y,a.w,a.h FROM scene_area a JOIN scene_map m USING(location)"
                        " WHERE a.location=?1 AND m.tactical ORDER BY a.id";
    if (!td_prepare(db, &row, areas, error)) return false;
    td_bind_text(row, 1, location);
    int status;
    unsigned area = 0;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        if (!area) memset(encounter->terrain, TD_WALL, sizeof encounter->terrain);
        ++area;
        int x = sqlite3_column_int(row, 0) - 1, y = sqlite3_column_int(row, 1) - 1;
        int w = sqlite3_column_int(row, 2), h = sqlite3_column_int(row, 3);
        for (int yy = y; yy < y + h; ++yy) {
            memset(&encounter->terrain[yy][x], TD_OPEN, (size_t)w);
            memset(&encounter->area_at[yy][x], (int)area, (size_t)w);
        }
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not load the tactical areas.");
    if (!area) return true;
    memset(encounter->area_links, 0, sizeof encounter->area_links);

    const char *props = "SELECT " LIVE_X "," LIVE_Y LIVE_PLACEMENTS
                        " WHERE p.location=?1 AND obj.pounds>0 AND COALESCE(damage.hp,1)>0";
    if (!td_prepare(db, &row, props, error)) return false;
    td_bind_text(row, 1, location);
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int x = sqlite3_column_int(row, 0), y = sqlite3_column_int(row, 1);
        if (x > 0 && y > 0) encounter->terrain[y - 1][x - 1] = TD_COVER;
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not load mapped objects.");

    const char *links =
        "WITH areas AS (SELECT id,row_number() OVER (ORDER BY id) AS idx FROM scene_area WHERE location=?1)"
        " SELECT a.idx,b.idx FROM scene_link l JOIN areas a ON a.id=l.a JOIN areas b ON b.id=l.b"
        LINK_BLOCKER " WHERE l.location=?1 AND" LINK_OPEN;
    if (!td_prepare(db, &row, links, error)) return false;
    td_bind_text(row, 1, location);
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int a = sqlite3_column_int(row, 0), b = sqlite3_column_int(row, 1);
        encounter->area_links[a][b] = encounter->area_links[b][a] = true;
    }
    sqlite3_finalize(row);
    return status == SQLITE_DONE || td_fail(error, "Could not load the tactical passages.");
}

bool td_scene_sync_area(sqlite3 *db, const char *location, int x, int y, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql = "UPDATE scene_map SET current_area=COALESCE((SELECT id FROM scene_area"
                      " WHERE location=?1 AND x<=?2 AND x+w>?2 AND y<=?3 AND y+h>?3),current_area),"
                      " current_x=?2,current_y=?3 WHERE location=?1 AND tactical";
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, location);
    sqlite3_bind_int(row, 2, x);
    sqlite3_bind_int(row, 3, y);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}

// A scout with no saved square starts at the scene entrance area. A newly
// summoned spirit and active followers share the player's current area.
#define SCOUT_ORIGIN " WITH origin AS (SELECT n.id,m.location,coalesce(s.area," \
    " CASE WHEN b.spirit IS NULL AND NOT EXISTS(SELECT 1 FROM travel_party WHERE npc_id=n.id AND following)" \
    " THEN m.start_area ELSE m.current_area END) area" \
    " FROM npc_combatant n JOIN scene_map m ON m.location=n.location_id" \
    " LEFT JOIN scout_position s ON s.npc=n.id AND s.location=m.location" \
    " LEFT JOIN familiar_bond b ON b.spirit=n.id" \
    " WHERE n.id=?1 AND m.location=?2 AND n.hp>0 AND NOT n.petrified AND n.side=?3" \
    " AND NOT EXISTS(SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id AND j.travelling))"
#define SCOUT_LINKS " FROM origin o JOIN scene_link l ON l.location=o.location AND o.area IN (l.a,l.b)" \
    LINK_BLOCKER " WHERE" LINK_OPEN

bool td_scout_view(sqlite3 *db, const TdPlayState *state, const char *observer, char **out)
{
    bool player = !strcmp(observer, "player");
    if (player && (!state->hp || state->petrified)) return false;
    const char *sql = " SELECT json_object('area',area,'routes',json((SELECT json_group_array(dest)"
        " FROM (SELECT CASE WHEN o.area=l.a THEN l.b ELSE l.a END dest" SCOUT_LINKS
        " ORDER BY dest)))) FROM origin";
    char *query = sqlite3_mprintf("%s%s", player ?
        "WITH origin AS (SELECT location,current_area area FROM scene_map WHERE location=?2)" : SCOUT_ORIGIN, sql);
    sqlite3_stmt *q = NULL;
    bool ok = query && td_prepare(db, &q, query, NULL);
    sqlite3_free(query);
    if (!ok) return false;
    if (!player) {
        td_bind_text(q, 1, observer + 4);
        sqlite3_bind_int(q, 3, TD_SIDE_PARTY);
    }
    td_bind_text(q, 2, state->location_id);
    if (sqlite3_step(q) == SQLITE_ROW) *out = sqlite3_mprintf("%s", td_column_text(q, 0));
    sqlite3_finalize(q);
    return *out != NULL;
}

bool td_scout_move(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    char id[65], area[65], extra;
    if (sscanf(dice->command->target, "npc:%64s %64s %c", id, area, &extra) != 2
        || !td_valid_id(id) || !td_valid_id(area))
        return td_fail(error, "Use scout npc:ID AREA.");
    sqlite3_stmt *q = NULL;
    const char *sql = SCOUT_ORIGIN
        " INSERT INTO scout_position(npc,location,area) SELECT o.id,o.location,?4" SCOUT_LINKS
        " AND ?4=CASE WHEN o.area=l.a THEN l.b ELSE l.a END"
        " ON CONFLICT(npc) DO UPDATE SET location=excluded.location,area=excluded.area,x=NULL,y=NULL";
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, id);
    td_bind_text(q, 2, state->location_id);
    sqlite3_bind_int(q, 3, TD_SIDE_PARTY);
    td_bind_text(q, 4, area);
    bool ok = td_step_done(db, q, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "The scout or the route is unavailable."));
    sqlite3_finalize(q);
    if (!ok || !td_prepare(db, &q, "UPDATE familiar_bond SET following=0 WHERE spirit=?1", error)) return false;
    td_bind_text(q, 1, id);
    ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    if (!ok || !td_prepare(db, &q, "UPDATE travel_party SET following=0 WHERE npc_id=?1", error)) return false;
    td_bind_text(q, 1, id);
    ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    if (!ok) return false;
    state->seconds += 6;
    snprintf(dice->result->message, sizeof dice->result->message, "Scout enters %s.", area);
    snprintf(dice->scene_events, sizeof dice->scene_events,
             "{\"type\":\"scout-entered\",\"npc\":\"%s\",\"area\":\"%s\"}", id, area);
    return true;
}

bool td_scout_together(sqlite3 *db, const char *id, bool *together, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "SELECT 1 FROM npc_combatant n WHERE n.id=?1 AND" TD_SCOUT_REMOTE, error)) return false;
    td_bind_text(q, 1, id);
    int rc = sqlite3_step(q);
    *together = rc == SQLITE_DONE;
    sqlite3_finalize(q);
    return rc == SQLITE_DONE || rc == SQLITE_ROW || td_fail(error, "Cannot read scout position.");
}

bool td_scout_pin(sqlite3 *db, const char *id, bool pin, TdError *error)
{
    sqlite3_stmt *q = NULL;
    const char *sql = pin ?
        "INSERT INTO scout_position(npc,location,area) SELECT ?1,m.location,m.current_area"
        " FROM scene_map m JOIN npc_combatant n ON n.location_id=m.location WHERE n.id=?1"
        " ON CONFLICT(npc) DO NOTHING" : "DELETE FROM scout_position WHERE npc=?1";
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, id);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    return ok;
}

bool td_scout_spawn(sqlite3 *db, const TdPlayState *state, TdEncounter *e, int seat, int x, int y, TdError *error)
{
    const TdNpc *npc = &e->fighters[seat].npc;
    if (npc->side != TD_SIDE_PARTY) {
        /* Only foes left behind by a contact break have a pinned position. */
        sqlite3_stmt *pin = NULL;
        if (!td_prepare(db,&pin,"SELECT s.area=m.current_area,s.x,s.y,m.tactical FROM scout_position s"
                       " JOIN scene_map m USING(location) WHERE s.npc=?1 AND s.location=?2",error)) return false;
        td_bind_text(pin,1,npc->id);
        td_bind_text(pin,2,state->location_id);
        int rc = sqlite3_step(pin);
        bool remote = rc == SQLITE_ROW && !sqlite3_column_int(pin,0);
        bool tactical = rc == SQLITE_ROW && sqlite3_column_int(pin,3);
        if (rc == SQLITE_ROW && sqlite3_column_type(pin,1) != SQLITE_NULL) {
            x = sqlite3_column_int(pin,1);
            y = sqlite3_column_int(pin,2);
        }
        sqlite3_finalize(pin);
        if (rc != SQLITE_DONE && rc != SQLITE_ROW) return td_fail(error,"Cannot check combatant position.");
        if (remote && !tactical) return td_fail(error,"That opponent is outside this area.");
        if (tactical && (x<1 || x>TD_BOARD_WIDTH || y<1 || y>TD_BOARD_HEIGHT))
            return td_fail(error,"Invalid combatant position.");
        return td_board_spawn_area(e,seat,x,y,tactical ? e->area_at[y-1][x-1] : 0,error);
    }
    sqlite3_stmt *q = NULL;
    const char *sql = SCOUT_ORIGIN
        " SELECT a.x,a.y,s.x,s.y FROM origin o JOIN scene_map m USING(location)"
        " JOIN scene_area a ON a.location=o.location AND a.id=o.area"
        " LEFT JOIN scout_position s ON s.npc=o.id WHERE m.tactical";
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, npc->id);
    td_bind_text(q, 2, state->location_id);
    sqlite3_bind_int(q, 3, TD_SIDE_PARTY);
    int rc = sqlite3_step(q), area = 0;
    if (rc == SQLITE_ROW) {
        int left = sqlite3_column_int(q, 0), top = sqlite3_column_int(q, 1);
        if (top >= 1 && top <= TD_BOARD_HEIGHT && left >= 1 && left <= TD_BOARD_WIDTH)
            area = e->area_at[top - 1][left - 1];
        if (sqlite3_column_type(q, 2) != SQLITE_NULL) {
            x = sqlite3_column_int(q, 2);
            y = sqlite3_column_int(q, 3);
        }
    }
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE && (rc != SQLITE_ROW || !area)) return td_fail(error, "Invalid scout area.");
    return td_board_spawn_area(e, seat, x, y, area, error);
}

bool td_scout_sync(sqlite3 *db, const TdNpc *npc, int x, int y, bool finished, TdError *error)
{
    if (!npc->hp) return true;
    if (npc->side != TD_SIDE_PARTY) {
        /* Keep pinned opponents current on later tactical turns. */
        sqlite3_stmt *pos = NULL;
        if (!td_prepare(db,&pos,"UPDATE scout_position SET x=?2,y=?3,area=coalesce(("
                         " SELECT a.id FROM scene_area a JOIN scene_map m USING(location)"
                         " WHERE m.tactical AND a.location=scout_position.location"
                         " AND ?2>=a.x AND ?2<a.x+a.w AND ?3>=a.y AND ?3<a.y+a.h),area)"
                         " WHERE npc=?1 AND location=?4",error)) return false;
        td_bind_text(pos,1,npc->id);
        sqlite3_bind_int(pos,2,x);
        sqlite3_bind_int(pos,3,y);
        td_bind_text(pos,4,npc->location_id);
        bool saved = td_step_done(db,pos,error);
        sqlite3_finalize(pos);
        return saved;
    }
    sqlite3_stmt *q = NULL;
    const char *sql = "INSERT INTO scout_position(npc,location,area,x,y)"
        " SELECT ?1,a.location,a.id,?3,?4 FROM scene_area a JOIN scene_map m USING(location)"
        " WHERE m.tactical AND a.location=?2 AND ?3>=a.x AND ?3<a.x+a.w AND ?4>=a.y AND ?4<a.y+a.h"
        " ON CONFLICT(npc) DO UPDATE SET location=excluded.location,area=excluded.area,x=?3,y=?4";
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, npc->id);
    td_bind_text(q, 2, npc->location_id);
    sqlite3_bind_int(q, 3, x);
    sqlite3_bind_int(q, 4, y);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    if (!ok || !finished || !npc->familiar_walk) return ok;
    bool together;
    if (!td_scout_together(db, npc->id, &together, error)) return false;
    if (!together) return td_execute(db, "UPDATE familiar_bond SET following=0 WHERE spirit='" TD_SPIRIT_ID "'", error);
    return td_execute(db, "DELETE FROM scout_position WHERE npc IN (SELECT spirit FROM familiar_bond WHERE following)", error);
}
