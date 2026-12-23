#include "game_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CELLS = TD_BOARD_WIDTH * TD_BOARD_HEIGHT };

static bool on_board(int x, int y)
{
    return x >= 1 && x <= TD_BOARD_WIDTH && y >= 1 && y <= TD_BOARD_HEIGHT;
}

static int cell(int x, int y) { return (y - 1) * TD_BOARD_WIDTH + x - 1; }
static int cell_x(int tile) { return tile % TD_BOARD_WIDTH + 1; }
static int cell_y(int tile) { return tile / TD_BOARD_WIDTH + 1; }

bool td_terrain_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE encounter_fighter ADD disengaged INTEGER NOT NULL DEFAULT 0 CHECK(disengaged IN (0,1));"
        "CREATE TABLE battlefield_terrain ("
        " location_id TEXT NOT NULL REFERENCES world_record(id),"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " kind INTEGER NOT NULL CHECK(kind IN (1,2)), PRIMARY KEY(location_id,x,y));"
        "INSERT OR IGNORE INTO inventory(name,quantity) SELECT 'Shortbow',1 FROM play_state;"
        "PRAGMA user_version=5;", error);
}

bool td_load_terrain(sqlite3 *db, const char *location, TdEncounter *encounter, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_scene_overlay(db, location, encounter, error)) return false;
    if (!td_prepare(db, &statement, "SELECT x,y,kind FROM battlefield_terrain WHERE location_id=?1"
        " UNION ALL SELECT x,y,kind FROM scene_feature WHERE location=?1",
                    error)) return false;
    td_bind_text(statement, 1, location);
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        int x = sqlite3_column_int(statement, 0), y = sqlite3_column_int(statement, 1);
        encounter->terrain[y - 1][x - 1] = (unsigned char)sqlite3_column_int(statement, 2);
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static bool terrain_is_clear(sqlite3 *db, const char *location, int x, int y, int tile, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT EXISTS(SELECT 1 FROM encounter_fighter f JOIN play_state p"
        " ON p.location_id=?1 WHERE f.active=1 AND f.x=?2 AND f.y=?3),"
        " (SELECT count(*) FROM world_record,json_each(body,'$.connections') WHERE world_record.id=?1),"
        " EXISTS(SELECT 1 FROM scene_map WHERE location=?1 AND tactical)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    sqlite3_bind_int(statement, 2, x);
    sqlite3_bind_int(statement, 3, y);
    int status = sqlite3_step(statement);
    bool ok = status == SQLITE_ROW;
    if (!ok) td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    else if (sqlite3_column_int(statement, 2)) ok = td_fail(error, "Terrain is pinned by the prepared scene draft.");
    else if (tile != TD_OPEN && sqlite3_column_int(statement, 0)) ok = td_fail(error, "A combatant occupies that square.");
    else if (tile != TD_OPEN) {
        int count = sqlite3_column_int(statement, 1);
        for (int i = 0; ok && i < count && i < 4; ++i) {
            int gate_x, gate_y;
            td_battle_gate((unsigned)i, &gate_x, &gate_y);
            if (x == gate_x && y == gate_y) ok = td_fail(error, "That square is an exit.");
        }
    }
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_terrain(TdCampaign *campaign, const char *location, int x, int y, const char *kind,
                     TdError *error)
{
    int tile = !strcmp(kind, "wall") ? TD_WALL : !strcmp(kind, "cover") ? TD_COVER : TD_OPEN;
    if (!on_board(x, y) || (tile == TD_OPEN && strcmp(kind, "clear"))) {
        return td_fail(error, "Use an on-board square and wall, cover, or clear.");
    }
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    char id[TD_LOCATION_ID_SIZE];
    bool ok = td_find_location(db, location, id, error)
        && terrain_is_clear(db, id, x, y, tile, error);
    sqlite3_stmt *statement = NULL;
    const char *sql = tile == TD_OPEN ? "DELETE FROM battlefield_terrain WHERE location_id=?1 AND x=?2 AND y=?3"
        : "INSERT INTO battlefield_terrain(location_id,x,y,kind) VALUES(?1,?2,?3,?4)"
          " ON CONFLICT(location_id,x,y) DO UPDATE SET kind=excluded.kind";
    if (ok && td_prepare(db, &statement, sql, error)) {
        td_bind_text(statement, 1, id);
        sqlite3_bind_int(statement, 2, x);
        sqlite3_bind_int(statement, 3, y);
        if (tile != TD_OPEN) sqlite3_bind_int(statement, 4, tile);
        ok = td_step_done(db, statement, error);
    } else ok = false;
    sqlite3_finalize(statement);
    return td_close_transaction(db, ok, error);
}

int td_board_distance(int ax, int ay, int bx, int by)
{
    int dx = abs(ax - bx), dy = abs(ay - by);
    return dx > dy ? dx : dy;
}

static bool passes_between(const TdEncounter *encounter, int x, int y, int xx, int yy)
{
    int from = encounter->area_at[y - 1][x - 1], to = encounter->area_at[yy - 1][xx - 1];
    bool diagonal = xx != x && yy != y;
    if (from != to && (!encounter->area_links[from][to] || diagonal)) return false;
    return !diagonal || encounter->terrain[y - 1][xx - 1] == TD_OPEN
        || encounter->terrain[yy - 1][x - 1] == TD_OPEN;
}

TdPushStep td_board_push_step(const TdEncounter *encounter, int seat, TdSquare step)
{
    const TdFighter *mover = &encounter->fighters[seat];
    if (!on_board(step.x, step.y)) return TD_PUSH_EDGE;
    if (encounter->terrain[step.y - 1][step.x - 1] != TD_OPEN
        || !passes_between(encounter, mover->x, mover->y, step.x, step.y)) return TD_PUSH_TERRAIN;
    for (int i = 0; i < encounter->count; ++i) {
        const TdFighter *other = &encounter->fighters[i];
        if (i != seat && other->active && other->x == step.x && other->y == step.y) return TD_PUSH_OCCUPIED;
    }
    return TD_PUSH_OPEN;
}

static bool moves_toward_fear(const TdEncounter *encounter, unsigned sources, int x, int y, int xx, int yy)
{
    for (int i = 0; sources && i < encounter->count; ++i) {
        if (!(sources & (1u << i))) continue;
        const TdFighter *source = &encounter->fighters[i];
        if (td_board_distance(xx, yy, source->x, source->y) < td_board_distance(x, y, source->x, source->y))
            return true;
    }
    return false;
}

static void distances(const TdPlayState *state, const TdEncounter *encounter, int seat, int limit,
                      unsigned fear_sources, int steps[CELLS], int previous[CELLS], int stay_in)
{
    bool blocked[CELLS] = {0};
    for (int i = 0; i < CELLS; ++i) blocked[i] = encounter->terrain[i / TD_BOARD_WIDTH][i % TD_BOARD_WIDTH] != TD_OPEN;
    for (int i = 0; i < encounter->count; ++i) {
        const TdFighter *fighter = &encounter->fighters[i];
        if (i != seat && fighter->active) blocked[cell(fighter->x, fighter->y)] = true;
    }
    for (int i = 0; i < CELLS; ++i) steps[i] = -1;
    const TdFighter *mover = &encounter->fighters[seat];
    int start = cell(mover->x, mover->y);
    int queue[CELLS] = {start};
    int count = 1;
    steps[start] = 0;
    if (previous) previous[start] = -1;
    TdWindArea wind = td_wind_area(state, encounter);
    bool weighted = encounter->has_difficult_terrain || (seat && wind.active);
    bool visited[CELLS] = {0};
    for (int i = 0; i < count; ++i) {
        int origin = queue[i];
        if (weighted) {
            origin = -1;
            // Keep the discovery order for ties, as in the unweighted search.
            for (int j = 0; j < count; ++j) {
                int candidate = queue[j];
                if (!visited[candidate] && (origin < 0 || steps[candidate] < steps[origin])) origin = candidate;
            }
        }
        visited[origin] = true;
        int x = cell_x(origin), y = cell_y(origin);
        if (steps[origin] == limit) continue;
        /* A single passage can end in another area, never route through it. */
        if (stay_in && encounter->area_at[y-1][x-1] != stay_in) continue;
        for (int yy = y - 1; yy <= y + 1; ++yy) {
            for (int xx = x - 1; xx <= x + 1; ++xx) {
                if (!on_board(xx, yy)) continue;
                int next = cell(xx, yy);
                if (blocked[next] || visited[next]) continue;
                if (!passes_between(encounter, x, y, xx, yy)) continue;
                if (moves_toward_fear(encounter, fear_sources, x, y, xx, yy)) continue;
                int cost = steps[origin] + td_movement_step_cost(encounter, &wind, seat,
                                                                 (TdSquare){x, y}, (TdSquare){xx, yy});
                if (cost > limit || (steps[next] >= 0 && steps[next] <= cost)) continue;
                if (steps[next] < 0) queue[count++] = next;
                steps[next] = cost;
                if (previous) previous[next] = origin;
            }
        }
    }
}

static void build_path(TdPath *path, int tile, const int previous[CELLS])
{
    path->count = 0;
    for (int at = tile; previous[at] >= 0; at = previous[at]) ++path->count;
    for (int i = path->count - 1; i >= 0; --i) {
        path->x[i] = cell_x(tile);
        path->y[i] = cell_y(tile);
        tile = previous[tile];
    }
}

bool td_board_enter_area(const TdPlayState *state, const TdEncounter *e, int area, TdPath *path, TdError *error)
{
    int steps[CELLS], previous[CELLS], best = -1;
    int origin = e->area_at[e->fighters[0].y-1][e->fighters[0].x-1];
    unsigned fear = td_fear_sources(e,0) & ~1u;
    distances(state,e,0,td_fighter_movement(e,0),fear,steps,previous,origin);
    for (int i=0; i<CELLS; ++i) {
        if (steps[i]<=0 || (best>=0 && steps[i]>=steps[best])
            || e->area_at[i/TD_BOARD_WIDTH][i%TD_BOARD_WIDTH]!=area) continue;
        best=i;
    }
    if (best<0) return td_fail(error,"No direct crossing within remaining movement. Step closer first.");
    build_path(path,best,previous);
    return true;
}

bool td_board_step(const TdPlayState *state, const TdEncounter *encounter, int seat,
                   int x, int y, bool careful, TdPath *path, TdError *error)
{
    if (!on_board(x, y)) return td_fail(error, "That square is outside the battlefield.");
    const TdFighter *fighter = &encounter->fighters[seat];
    unsigned fear_sources = td_fear_sources(encounter, seat) & ~(1u << seat);
    if (moves_toward_fear(encounter, fear_sources, fighter->x, fighter->y, x, y))
        return td_fail(error, "A frightened combatant cannot willingly move closer to the source of its fear.");
    int steps[CELLS], previous[CELLS];
    int budget = td_fighter_movement(encounter, seat);
    distances(state, encounter, seat, careful ? budget / 2 : budget, fear_sources, steps, previous, 0);
    int target = cell(x, y);
    if (steps[target] < 0) return td_fail(error, "That square is occupied or beyond your remaining movement.");
    if (!steps[target]) return td_fail(error, "You are already in that square.");
    build_path(path, target, previous);
    return true;
}

void td_board_approach(const TdPlayState *state, const TdEncounter *encounter, int seat, int x, int y, int reach,
                       bool require_sight, TdPath *path)
{
    const TdFighter *fighter = &encounter->fighters[seat];
    int steps[CELLS], previous[CELLS];
    unsigned fear_sources = td_fear_sources(encounter, seat) & ~(1u << seat);
    distances(state, encounter, seat, td_fighter_movement(encounter, seat), fear_sources, steps, previous, 0);
    int best = cell(fighter->x, fighter->y);
    int best_range = td_board_distance(fighter->x, fighter->y, x, y);
    bool best_clear = !require_sight || td_board_line_of_effect(encounter, fighter->x, fighter->y, x, y);
    for (int tile = 0; tile < CELLS; ++tile) {
        if (steps[tile] < 0) continue;
        int tx = cell_x(tile), ty = cell_y(tile);
        int range = td_board_distance(tx, ty, x, y);
        bool clear = !require_sight || td_board_line_of_effect(encounter, tx, ty, x, y);
        bool ready = range <= reach && clear, best_ready = best_range <= reach && best_clear;
        bool better = ready != best_ready ? ready
            : ready ? steps[tile] < steps[best] : range < best_range || (range == best_range && clear && !best_clear);
        bool same_range = range == best_range;
        bool closer_line = abs(tx - x) + abs(ty - y)
                         < abs(cell_x(best) - x) + abs(cell_y(best) - y);
        if (better || (same_range && clear == best_clear
            && (steps[tile] < steps[best] || (steps[tile] == steps[best] && closer_line)))) {
            best = tile;
            best_range = range;
            best_clear = clear;
        }
    }
    build_path(path, best, previous);
}

bool td_board_spawn(TdEncounter *encounter, int seat, int x, int y, TdError *error)
{
    return td_board_spawn_area(encounter, seat, x, y, 0, error);
}

bool td_board_spawn_area(TdEncounter *encounter, int seat, int x, int y, int area, TdError *error)
{
    int chosen = -1, nearest = CELLS;
    for (int i = 0; i < CELLS; ++i) {
        int ix = cell_x(i), iy = cell_y(i), range = td_board_distance(ix, iy, x, y);
        if (area && encounter->area_at[iy - 1][ix - 1] != area) continue;
        if (range >= nearest || encounter->terrain[iy - 1][ix - 1] != TD_OPEN
            || encounter->spell_walls[iy - 1][ix - 1]) continue;
        bool occupied = false;
        for (int j = 0; j < seat; ++j) {
            const TdFighter *fighter = &encounter->fighters[j];
            occupied |= fighter->active && fighter->x == ix && fighter->y == iy;
        }
        if (!occupied) {
            chosen = i;
            nearest = range;
        }
    }
    if (chosen < 0) return td_fail(error, "The battlefield has no free square for a combatant.");
    encounter->fighters[seat].x = cell_x(chosen);
    encounter->fighters[seat].y = cell_y(chosen);
    return true;
}

static void route_square(sqlite3_stmt *row, int *x, int *y)
{
    if (sqlite3_column_type(row, 1) == SQLITE_NULL) {
        td_battle_gate((unsigned)sqlite3_column_int(row, 0), x, y);
    } else {
        *x = sqlite3_column_int(row, 1);
        *y = sqlite3_column_int(row, 2);
    }
}

bool td_board_choose_exit(sqlite3 *db, const TdPlayState *state, const char *preferred,
                          const TdEncounter *encounter, int seat, char title[TD_MAX_NAME + 1],
                          TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT route.key,e.x,e.y,dest.title FROM world_record AS source"
        " JOIN json_each(source.body,'$.connections') AS route"
        " JOIN world_record AS dest ON dest.title=route.value AND dest.kind='location'"
        " LEFT JOIN scene_map m ON m.location=source.id AND m.tactical"
        " LEFT JOIN scene_entrance e ON e.location=m.location AND e.destination=dest.id"
        " WHERE source.id=?1 AND route.type='text' AND NOT EXISTS"
        " (SELECT 1 FROM scene_prop p WHERE p.location=source.id AND p.exit_id=dest.id AND p.moved=0)"
        " ORDER BY route.key";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state->location_id);
    int steps[CELLS];
    distances(state, encounter, seat, 2 * CELLS, td_fear_sources(encounter, seat) & ~(1u << seat), steps, NULL, 0);
    title[0] = '\0';
    int shortest = 2 * CELLS, status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        int x, y;
        route_square(statement, &x, &y);
        int length = steps[cell(x, y)];
        if (length < 0) continue;
        const char *name = td_column_text(statement, 3);
        bool preferred_here = !strcmp(name, preferred);
        if (preferred_here || length < shortest) {
            snprintf(title, TD_MAX_NAME + 1, "%s", name);
            shortest = length;
        }
        if (preferred_here) break;
    }
    bool ok = status == SQLITE_DONE || status == SQLITE_ROW
        || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_board_exit(sqlite3 *db, const char *from, const char *destination, int *x, int *y,
                   char to[TD_LOCATION_ID_SIZE], char title[TD_MAX_NAME + 1], TdError *error)
{
    if (!td_route(db, from, destination, to, title, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT route.key,e.x,e.y FROM world_record w JOIN json_each(w.body,'$.connections') AS route"
        " LEFT JOIN scene_map m ON m.location=w.id AND m.tactical"
        " LEFT JOIN scene_entrance e ON e.location=m.location AND e.destination=?3"
        " WHERE w.id=?1 AND route.value=?2 LIMIT 1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, from);
    td_bind_text(statement, 2, title);
    td_bind_text(statement, 3, to);
    bool ok = sqlite3_step(statement) == SQLITE_ROW;
    if (ok) {
        route_square(statement, x, y);
    } else td_fail(error, "Could not place that exit on the battlefield.");
    sqlite3_finalize(statement);
    return ok;
}

void td_battle_gate(unsigned index, int *x, int *y)
{
    static const int gates[][2] = {{1, 4}, {TD_BOARD_WIDTH, 4}, {8, 1}, {8, TD_BOARD_HEIGHT}};
    unsigned gate = index % (sizeof gates / sizeof gates[0]);
    *x = gates[gate][0];
    *y = gates[gate][1];
}

static bool cone_square(int x, int y, int dx, int dy, int reach)
{
    int ax = abs(dx), ay = abs(dy);
    if (ax > 2 * ay) {
        int depth = dx > 0 ? x : -x;
        return depth > 0 && depth <= reach && 2 * abs(y) <= depth;
    }
    if (ay > 2 * ax) {
        int depth = dy > 0 ? y : -y;
        return depth > 0 && depth <= reach && 2 * abs(x) <= depth;
    }
    int forward_x = dx > 0 ? x : -x;
    int forward_y = dy > 0 ? y : -y;
    int depth = forward_x > forward_y ? forward_x : forward_y;
    return forward_x >= 0 && forward_y >= 0 && depth > 0 && depth <= reach
        && 2 * abs(forward_x - forward_y) <= depth;
}

static bool cube_square(int x, int y, TdSquare origin, int dx, int dy, int reach)
{
    int half = (reach - 1) / 2;
    int east = dx > 0 ? x - origin.x : origin.x - x;
    int south = dy > 0 ? y - origin.y : origin.y - y;
    if (abs(dx) > 2 * abs(dy)) {
        int first = origin.y > half ? origin.y - half : 1;
        return east >= 1 && east <= reach && y >= first && y < first + reach;
    }
    if (abs(dy) > 2 * abs(dx)) {
        int first = origin.x > half ? origin.x - half : 1;
        return south >= 1 && south <= reach && x >= first && x < first + reach;
    }
    return (dx || dy) && east >= 1 && east <= reach && south >= 1 && south <= reach;
}

void td_board_area(const TdEncounter *encounter, TdAreaShape shape, int reach, TdSquare origin, TdSquare aim,
                   bool tiles[TD_BOARD_HEIGHT][TD_BOARD_WIDTH])
{
    int dx = aim.x - origin.x, dy = aim.y - origin.y;
    if (shape == TD_LINE) {
        int distance = td_board_distance(origin.x, origin.y, aim.x, aim.y);
        if (!distance) return;
        for (int step = 1; step <= reach; ++step) {
            /* Round ties toward the larger tile coordinate, like the reference grid. */
            int x = (2 * (origin.x * distance + dx * step) + distance) / (2 * distance);
            int y = (2 * (origin.y * distance + dy * step) + distance) / (2 * distance);
            if (!on_board(x, y) || encounter->terrain[y - 1][x - 1] != TD_OPEN) break;
            tiles[y - 1][x - 1] = true;
        }
        return;
    }
    if (shape == TD_CONE && !dx && !dy) return;
    for (int y = 1; y <= TD_BOARD_HEIGHT; ++y) {
        for (int x = 1; x <= TD_BOARD_WIDTH; ++x) {
            bool included = shape == TD_BURST ? td_board_distance(origin.x, origin.y, x, y) <= reach
                : shape == TD_CUBE ? cube_square(x, y, origin, dx, dy, reach)
                : cone_square(x - origin.x, y - origin.y, dx, dy, reach);
            if (included && encounter->terrain[y - 1][x - 1] != TD_WALL
                && td_board_line_of_effect(encounter, origin.x, origin.y, x, y)) tiles[y - 1][x - 1] = true;
        }
    }
}
