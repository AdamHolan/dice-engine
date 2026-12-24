#include "game_internal.h"

#include <stdio.h>
#include <string.h>

enum { AT_START = 1, AT_END = 2, ON_ENTRY = 4, ON_CAST = 8, EACH_STEP = 16 };

/* Zone parameters follow OGM's battlemap/zones-spells.ts. Ranges are in squares. */
static const TdZoneRule spells[] = {
    {.slug = "fog-cloud", .kind = TD_FOG_CLOUD, .min_level = 1, .range = 24, .duration = 3600,
     .dispersible = true, .obscures = true},
    {.slug = "stinking-cloud", .kind = TD_STINKING_CLOUD, .min_level = 3, .range = 18, .duration = 60,
     .triggers = AT_START, .save = TD_CON, .dispersible = true, .obscures = true},
    {.slug = "cloudkill", .kind = TD_CLOUDKILL, .min_level = 5, .range = 24, .duration = 600,
     .drift_steps = 2, .triggers = AT_START | ON_ENTRY, .save = TD_CON,
     .damage = TD_POISON, .damage_name = "poison", .damage_dice = 5, .dice_per_slot = 1, .damage_sides = 8,
     .dispersible = true, .obscures = true},
    {.slug = "incendiary-cloud", .kind = TD_INCENDIARY_CLOUD, .min_level = 8, .range = 30, .duration = 60,
     .drift_steps = 2, .triggers = ON_CAST | AT_END | ON_ENTRY, .save = TD_DEX,
     .damage = TD_FIRE, .damage_name = "fire", .damage_dice = 10, .damage_sides = 8,
     .dispersible = true, .obscures = true},
    {.slug = "sleet-storm", .kind = TD_SLEET_STORM, .min_level = 3, .range = 30, .duration = 60,
     .triggers = AT_START | ON_ENTRY, .save = TD_DEX, .obscures = true, .move_cost = 2, .knocks_prone = true},
    {.slug = "grease", .ground_only = true, .kind = TD_GREASE_AREA, .min_level = 1, .range = 12, .duration = 60,
     .triggers = ON_CAST | ON_ENTRY | AT_END, .save = TD_DEX, .move_cost = 2, .knocks_prone = true,
     .independent = true, .square_size = 2},
    {.slug = "ball-bearings", .ground_only = true, .kind = TD_BEARINGS_AREA,
     .triggers = ON_ENTRY, .save = TD_DEX, .knocks_prone = true,
     .independent = true, .careful_skips = true, .square_size = 2},
    {.slug = "spike-growth", .ground_only = true, .kind = TD_SPIKE_GROWTH, .min_level = 2, .range = 30, .duration = 600,
     .triggers = EACH_STEP, .move_cost = 2,
     .damage = TD_PIERCING, .damage_name = "piercing", .damage_dice = 2, .damage_sides = 4},
    {.slug = "caltrops", .ground_only = true, .kind = TD_CALTROPS_AREA, .triggers = ON_ENTRY, .save = TD_DEX, .square_size = 1,
     .independent = true, .careful_skips = true, .wounds_on_failure = true,
     .damage = TD_PIERCING, .damage_name = "piercing"},
    {.slug = "entangle", .ground_only = true, .kind = TD_ENTANGLE, .min_level = 1, .range = 18, .duration = 60,
     .triggers = ON_CAST, .save = TD_STR, .square_size = 4, .move_cost = 2, .restrains = true},
    {.slug = "web", .kind = TD_WEB, .min_level = 2, .range = 12, .duration = 3600,
     .triggers = AT_START | ON_ENTRY, .save = TD_DEX, .square_size = 4,
     .move_cost = 2, .restrains = true, .lightly_obscures = true},
    {.slug = "burning-web", .kind = TD_BURNING_WEB_AREA, .duration = 12,
     .triggers = AT_START, .square_size = 1, .independent = true,
     .damage = TD_FIRE, .damage_name = "fire", .damage_dice = 2, .damage_sides = 4},
    {.slug = "ice-storm", .ground_only = true, .kind = TD_ICE_STORM_AREA, .min_level = 4, .duration = 12, .independent = true, .move_cost = 2},
    {.slug = "black-tentacles", .kind = TD_BLACK_TENTACLES, .min_level = 4, .range = 18, .duration = 60,
     .triggers = AT_START | ON_ENTRY | ON_CAST, .save = TD_DEX, .square_size = 4, .move_cost = 2, .restrains = true,
     .damage = TD_BLUDGEONING, .damage_name = "bludgeoning", .damage_dice = 3, .damage_sides = 6,
     .dexterity_escape = true, .damages_held_at_start = true},
    {.slug = "insect-plague", .kind = TD_INSECT_PLAGUE, .min_level = 5, .range = 60, .duration = 600,
     .triggers = ON_CAST | ON_ENTRY | AT_END, .save = TD_CON, .move_cost = 2, .lightly_obscures = true,
     .damage = TD_PIERCING, .damage_name = "piercing", .damage_dice = 4, .damage_sides = 10, .dice_per_slot = 1},
    {.slug = "wall-of-fire", .kind = TD_WALL_OF_FIRE, .min_level = 4, .range = 24, .duration = 60,
     .triggers = ON_CAST | ON_ENTRY | AT_END, .save = TD_DEX, .wall_length = 12, .hot_depth = 2, .obscures = true,
     .damage = TD_FIRE, .damage_name = "fire", .damage_dice = 5, .damage_sides = 8, .dice_per_slot = 1},
    {.slug = "wall-of-thorns", .kind = TD_WALL_OF_THORNS, .min_level = 6, .range = 24, .duration = 600,
     .triggers = ON_CAST | ON_ENTRY | AT_END, .save = TD_DEX, .wall_length = 12, .obscures = true, .move_cost = 4,
     .damage = TD_SLASHING, .damage_name = "slashing", .damage_dice = 7, .damage_sides = 8, .dice_per_slot = 1},
    {.slug = "blade-barrier", .kind = TD_BLADE_BARRIER, .min_level = 6, .range = 18, .duration = 600,
     .triggers = AT_START | ON_ENTRY, .save = TD_DEX, .wall_length = 20, .move_cost = 2, .cover = 5,
     .damage = TD_SLASHING, .damage_name = "slashing", .damage_dice = 6, .damage_sides = 10},
};

const TdZoneRule *td_zone_spell(const char *request)
{
    for (size_t i = 0; i < sizeof spells / sizeof spells[0]; ++i) {
        if (!spells[i].min_level || spells[i].kind == TD_ICE_STORM_AREA) continue;
        size_t size = strlen(spells[i].slug);
        if (!strncmp(request, spells[i].slug, size)
            && (request[size] == ' ' || request[size] == '@' || !request[size])) return &spells[i];
    }
    return NULL;
}

static const TdZoneRule *rule_for(int kind)
{
    for (size_t i = 0; i < sizeof spells / sizeof spells[0]; ++i) {
        if (spells[i].kind == kind) return &spells[i];
    }
    return NULL;
}

int td_area_duration(int kind)
{
    return rule_for(kind)->duration;
}

bool td_areas_migrate(sqlite3 *db, int from_version, TdError *error)
{
    if (!td_execute(db, "CREATE TABLE encounter_hazard_next ("
        " encounter_id INTEGER NOT NULL, slot INTEGER NOT NULL CHECK(slot BETWEEN 8 AND 31),"
        " source INTEGER NOT NULL, kind INTEGER NOT NULL CHECK(kind IN (16,17,19,22,29)),"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " level INTEGER NOT NULL CHECK(level BETWEEN 0 AND 9), expires INTEGER NOT NULL, dc INTEGER NOT NULL,"
        " entries INTEGER NOT NULL CHECK(entries BETWEEN 0 AND 255),"
        " held INTEGER NOT NULL CHECK(held BETWEEN 0 AND 255),"
        " PRIMARY KEY(encounter_id,slot),"
        " FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE);"
        " CREATE TABLE IF NOT EXISTS encounter_hazard AS SELECT * FROM encounter_hazard_next WHERE 0;", error)
        || !td_execute(db, from_version >= 41
            ? "INSERT INTO encounter_hazard_next SELECT * FROM encounter_hazard;"
            : "INSERT INTO encounter_hazard_next"
              " SELECT encounter_id,slot,source,kind,x,y,level,expires,dc,entries,0 FROM encounter_hazard;", error)
        || !td_execute(db, "DROP TABLE encounter_hazard; ALTER TABLE encounter_hazard_next RENAME TO encounter_hazard;", error))
        return false;
    return td_execute(db, "CREATE TABLE IF NOT EXISTS encounter_cloud ("
        " encounter_id INTEGER NOT NULL, source INTEGER NOT NULL,"
        " kind INTEGER NOT NULL CHECK(kind IN (11,12)),"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " level INTEGER NOT NULL CHECK(level BETWEEN 1 AND 9), expires INTEGER NOT NULL, dc INTEGER NOT NULL,"
        " PRIMARY KEY(encounter_id,source),"
        " FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE);"
        " CREATE TABLE encounter_cloud_next ("
        " encounter_id INTEGER NOT NULL, source INTEGER NOT NULL,"
        " kind INTEGER NOT NULL CHECK(kind BETWEEN 11 AND 15 OR kind IN (18,20,21) OR kind BETWEEN 23 AND 27),"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " level INTEGER NOT NULL CHECK(level BETWEEN 1 AND 9), expires INTEGER NOT NULL, dc INTEGER NOT NULL,"
        " entries INTEGER NOT NULL CHECK(entries BETWEEN 0 AND 255),"
        " held INTEGER NOT NULL CHECK(held BETWEEN 0 AND 255),"
        " burned INTEGER NOT NULL CHECK(burned BETWEEN 0 AND 65535),"
        " end_x INTEGER NOT NULL CHECK(end_x BETWEEN 0 AND 15),"
        " end_y INTEGER NOT NULL CHECK(end_y BETWEEN 0 AND 9),"
        " hot_side INTEGER NOT NULL CHECK(hot_side BETWEEN -1 AND 1),"
        " rule_snapshot_version INTEGER NOT NULL DEFAULT 0 CHECK(rule_snapshot_version BETWEEN 0 AND 3),"
        " rule_roll_timing INTEGER NOT NULL DEFAULT 0 CHECK(rule_roll_timing BETWEEN 0 AND 1),"
        " rule_pool_scope INTEGER NOT NULL DEFAULT 0 CHECK(rule_pool_scope BETWEEN 0 AND 3),"
        " rule_save_numerator INTEGER NOT NULL DEFAULT 0 CHECK(rule_save_numerator BETWEEN 0 AND 20),"
        " rule_save_denominator INTEGER NOT NULL DEFAULT 1 CHECK(rule_save_denominator BETWEEN 1 AND 20),"
        " rule_step_count INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_count BETWEEN 0 AND 6),"
        " rule_step_0_op INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_0_op BETWEEN 0 AND 31),"
        " rule_step_0_guard INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_0_guard BETWEEN 0 AND 2),"
        " rule_step_1_op INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_1_op BETWEEN 0 AND 31),"
        " rule_step_1_guard INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_1_guard BETWEEN 0 AND 2),"
        " rule_step_2_op INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_2_op BETWEEN 0 AND 31),"
        " rule_step_2_guard INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_2_guard BETWEEN 0 AND 2),"
        " rule_step_3_op INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_3_op BETWEEN 0 AND 31),"
        " rule_step_3_guard INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_3_guard BETWEEN 0 AND 2),"
        " rule_step_4_op INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_4_op BETWEEN 0 AND 31),"
        " rule_step_4_guard INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_4_guard BETWEEN 0 AND 2),"
        " rule_step_5_op INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_5_op BETWEEN 0 AND 31),"
        " rule_step_5_guard INTEGER NOT NULL DEFAULT 0 CHECK(rule_step_5_guard BETWEEN 0 AND 2),"
        " rule_pool_base_level INTEGER NOT NULL DEFAULT 0 CHECK(rule_pool_base_level BETWEEN 0 AND 9),"
        " rule_pool_count INTEGER NOT NULL DEFAULT 0 CHECK(rule_pool_count BETWEEN 0 AND 20),"
        " rule_pool_sides INTEGER NOT NULL DEFAULT 0 CHECK(rule_pool_sides BETWEEN 0 AND 20),"
        " rule_pool_bonus INTEGER NOT NULL DEFAULT 0 CHECK(rule_pool_bonus BETWEEN 0 AND 100),"
        " rule_pool_per_slot INTEGER NOT NULL DEFAULT 0 CHECK(rule_pool_per_slot BETWEEN 0 AND 10),"
        " rule_second_pool_count INTEGER NOT NULL DEFAULT 0 CHECK(rule_second_pool_count BETWEEN 0 AND 20),"
        " rule_second_pool_sides INTEGER NOT NULL DEFAULT 0 CHECK(rule_second_pool_sides BETWEEN 0 AND 20),"
        " rule_second_pool_bonus INTEGER NOT NULL DEFAULT 0 CHECK(rule_second_pool_bonus BETWEEN 0 AND 100),"
        " rule_second_pool_per_slot INTEGER NOT NULL DEFAULT 0 CHECK(rule_second_pool_per_slot BETWEEN 0 AND 10),"
        " rule_second_damage_type INTEGER NOT NULL DEFAULT 0 CHECK(rule_second_damage_type BETWEEN 0 AND 12),"
        " CHECK((kind BETWEEN 25 AND 27 AND end_x>0 AND end_y>0 AND (x<>end_x OR y<>end_y)"
        " AND ((kind=25 AND hot_side<>0) OR (kind<>25 AND hot_side=0)))"
        " OR (kind<25 AND end_x=0 AND end_y=0 AND hot_side=0)),"
        " PRIMARY KEY(encounter_id,source),"
        " FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE);", error)
        && td_execute(db, from_version >= 58
            ? "INSERT INTO encounter_cloud_next SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side,"
              "rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,rule_save_denominator,rule_step_count,"
              "rule_step_0_op,rule_step_0_guard,rule_step_1_op,rule_step_1_guard,rule_step_2_op,rule_step_2_guard,"
              "rule_step_3_op,rule_step_3_guard,rule_step_4_op,rule_step_4_guard,rule_step_5_op,rule_step_5_guard,"
              "rule_pool_base_level,rule_pool_count,rule_pool_sides,rule_pool_bonus,rule_pool_per_slot,"
              "rule_second_pool_count,rule_second_pool_sides,rule_second_pool_bonus,rule_second_pool_per_slot,rule_second_damage_type FROM encounter_cloud;"
            : from_version >= 57
            ? "INSERT INTO encounter_cloud_next SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side,"
              "rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,rule_save_denominator,rule_step_count,"
              "rule_step_0_op,rule_step_0_guard,rule_step_1_op,rule_step_1_guard,rule_step_2_op,rule_step_2_guard,"
              "rule_step_3_op,rule_step_3_guard,rule_step_4_op,rule_step_4_guard,rule_step_5_op,rule_step_5_guard,"
              "rule_pool_base_level,rule_pool_count,rule_pool_sides,rule_pool_bonus,rule_pool_per_slot,0,0,0,0,0 FROM encounter_cloud;"
            : from_version >= 56
            ? "INSERT INTO encounter_cloud_next(encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side,"
              "rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,rule_save_denominator,rule_step_count,"
              "rule_step_0_op,rule_step_0_guard,rule_step_1_op,rule_step_1_guard,rule_step_2_op,rule_step_2_guard,"
              "rule_step_3_op,rule_step_3_guard,rule_step_4_op,rule_step_4_guard,rule_step_5_op,rule_step_5_guard)"
              " SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side,"
              "rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,rule_save_denominator,rule_step_count,"
              "rule_step_0_op,rule_step_0_guard,rule_step_1_op,rule_step_1_guard,rule_step_2_op,rule_step_2_guard,"
              "rule_step_3_op,rule_step_3_guard,rule_step_4_op,rule_step_4_guard,rule_step_5_op,rule_step_5_guard FROM encounter_cloud;"
            : from_version >= 43
            ? "INSERT INTO encounter_cloud_next(encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side)"
              " SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side FROM encounter_cloud;"
            : from_version >= 41
            ? "INSERT INTO encounter_cloud_next(encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side)"
              " SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,0,0,0 FROM encounter_cloud;"
            : from_version >= 37
            ? "INSERT INTO encounter_cloud_next(encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side)"
              " SELECT encounter_id,source,kind,x,y,level,expires,dc,entries,0,0,0,0,0 FROM encounter_cloud;"
            : "INSERT INTO encounter_cloud_next(encounter_id,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side)"
              " SELECT encounter_id,source,kind,x,y,level,expires,dc,0,0,0,0,0,0 FROM encounter_cloud;", error)
        && td_execute(db, "DROP TABLE encounter_cloud; ALTER TABLE encounter_cloud_next RENAME TO encounter_cloud;", error);
}

static int perpendicular_step(int component, int span)
{
    return 2 * component >= span ? 1 : 2 * component < -span ? -1 : 0;
}

static void wall_tiles(const TdEncounter *encounter, const TdAreaEffect *area, const TdZoneRule *rule,
                       bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH], bool heat[TD_BOARD_HEIGHT][TD_BOARD_WIDTH])
{
    int span = td_board_distance(area->x, area->y, area->end_x, area->end_y);
    int dx = area->end_x - area->x, dy = area->end_y - area->y;
    int hot_x = perpendicular_step(-dy, span) * area->hot_side;
    int hot_y = perpendicular_step(dx, span) * area->hot_side;
    for (int step = 0; step <= span; ++step) {
        int x = (2 * (area->x * span + dx * step) + span) / (2 * span);
        int y = (2 * (area->y * span + dy * step) + span) / (2 * span);
        if (encounter->terrain[y - 1][x - 1] == TD_WALL) continue;
        cells[y - 1][x - 1] = true;
        if (!heat) continue;
        for (int depth = 1; depth <= rule->hot_depth; ++depth) {
            int xx = x + hot_x * depth, yy = y + hot_y * depth;
            if (xx >= 1 && xx <= TD_BOARD_WIDTH && yy >= 1 && yy <= TD_BOARD_HEIGHT
                && encounter->terrain[yy - 1][xx - 1] != TD_WALL) heat[yy - 1][xx - 1] = true;
        }
    }
}

static void area_tiles(const TdEncounter *encounter, const TdAreaEffect *area,
                       bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH])
{
    const TdZoneRule *rule = rule_for(area->kind);
    if (rule->wall_length) {
        wall_tiles(encounter, area, rule, cells, NULL);
        return;
    }
    if (rule->square_size) {
        for (int y = area->y; y < area->y + rule->square_size && y <= TD_BOARD_HEIGHT; ++y) {
            for (int x = area->x; x < area->x + rule->square_size && x <= TD_BOARD_WIDTH; ++x) {
                int bit = (y - area->y) * rule->square_size + x - area->x;
                if (!(area->burned & (1u << bit)) && encounter->terrain[y - 1][x - 1] == TD_OPEN
                    && td_board_line_of_effect(encounter, area->x, area->y, x, y)) cells[y - 1][x - 1] = true;
            }
        }
        return;
    }
    TdSquare point = {area->x, area->y};
    int radius = area->kind == TD_FOG_CLOUD ? 4 * area->level : 4;
    td_board_area(encounter, TD_BURST, radius, point, point, cells);
}

static void refresh_area_terrain(TdEncounter *encounter)
{
    memset(encounter->obscured, 0, sizeof encounter->obscured);
    memset(encounter->lightly_obscured, 0, sizeof encounter->lightly_obscured);
    memset(encounter->air_cost, 0, sizeof encounter->air_cost);
    memset(encounter->movement_cost, 0, sizeof encounter->movement_cost);
    memset(encounter->hazards, 0, sizeof encounter->hazards);
    memset(encounter->spell_walls, 0, sizeof encounter->spell_walls);
    memset(encounter->wall_heat, 0, sizeof encounter->wall_heat);
    memset(encounter->spell_cover, 0, sizeof encounter->spell_cover);
    encounter->has_difficult_terrain = false;
    for (int slot = 0; slot < TD_AREA_LIMIT; ++slot) {
        const TdAreaEffect *cloud = &encounter->areas[slot];
        const TdZoneRule *spell = rule_for(cloud->kind);
        if (!spell) continue;
        bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        bool heat[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        if (spell->wall_length) wall_tiles(encounter, cloud, spell, cells, heat);
        else area_tiles(encounter, cloud, cells);
        encounter->has_difficult_terrain |= spell->move_cost > 1;
        for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
            for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
                encounter->obscured[y][x] |= spell->obscures && cells[y][x];
                encounter->lightly_obscured[y][x] |= spell->lightly_obscures && cells[y][x];
                encounter->hazards[y][x] |= ((spell->independent || (spell->move_cost > 1 && !spell->obscures)
                                             || spell->wall_length) && cells[y][x]) || heat[y][x];
                encounter->spell_walls[y][x] |= spell->wall_length && cells[y][x];
                encounter->wall_heat[y][x] |= heat[y][x] && !cells[y][x];
                encounter->spell_cover[y][x] |= spell->cover && cells[y][x];
                if (!spell->ground_only && cells[y][x] && spell->move_cost > encounter->air_cost[y][x])
                    encounter->air_cost[y][x] = (unsigned char)spell->move_cost;
                if (cells[y][x] && spell->move_cost > encounter->movement_cost[y][x])
                    encounter->movement_cost[y][x] = (unsigned char)spell->move_cost;
            }
        }
    }
}

bool td_areas_load(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter, TdError *error)
{
    if (!encounter->count) return true;
    sqlite3_stmt *row = NULL;
    const char *sql = "SELECT source,source,kind,x,y,level,expires,dc,entries,held,burned,end_x,end_y,hot_side,"
                      "rule_snapshot_version,rule_roll_timing,rule_pool_scope,rule_save_numerator,rule_save_denominator,rule_step_count,"
                      "rule_step_0_op,rule_step_0_guard,rule_step_1_op,rule_step_1_guard,rule_step_2_op,rule_step_2_guard,"
                      "rule_step_3_op,rule_step_3_guard,rule_step_4_op,rule_step_4_guard,rule_step_5_op,rule_step_5_guard,"
                      "rule_pool_base_level,rule_pool_count,rule_pool_sides,rule_pool_bonus,rule_pool_per_slot,"
                      "rule_second_pool_count,rule_second_pool_sides,rule_second_pool_bonus,rule_second_pool_per_slot,rule_second_damage_type"
                      ",origin_cast_id FROM encounter_cloud WHERE encounter_id=1"
                      " UNION ALL SELECT slot,source,kind,x,y,level,expires,dc,entries,held,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,NULL FROM encounter_hazard WHERE encounter_id=1";
    if (!td_prepare(db, &row, sql, error)) return false;
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int slot = sqlite3_column_int(row, 0), source = sqlite3_column_int(row, 1);
        if (source < 0 || source >= encounter->count || slot < 0 || slot >= TD_AREA_LIMIT) break;
        int kind = sqlite3_column_int(row, 2), expires = sqlite3_column_int(row, 6);
        if (expires && expires <= state->seconds) continue;
        if (slot < TD_FIGHTERS_MAX && (!encounter->fighters[source].active
            || (!source && (!state->hp || (int)td_active_concentration(state) != kind)))) continue;
        encounter->areas[slot] = (TdAreaEffect){.kind = kind, .source = source, .x = sqlite3_column_int(row, 3),
            .y = sqlite3_column_int(row, 4), .level = sqlite3_column_int(row, 5), .expires = expires,
            .dc = sqlite3_column_int(row, 7), .entries = (unsigned)sqlite3_column_int(row, 8),
            .held = (unsigned)sqlite3_column_int(row, 9), .burned = (unsigned)sqlite3_column_int(row, 10),
            .end_x = sqlite3_column_int(row, 11), .end_y = sqlite3_column_int(row, 12),
            .hot_side = sqlite3_column_int(row, 13), .rule_snapshot_version = sqlite3_column_int(row, 14),
            .rule_roll_timing = sqlite3_column_int(row, 15), .rule_pool_scope = sqlite3_column_int(row, 16),
            .rule_save_numerator = sqlite3_column_int(row, 17), .rule_save_denominator = sqlite3_column_int(row, 18),
            .rule_step_count = sqlite3_column_int(row, 19)};
        for (int step = 0; step < 6; ++step) {
            encounter->areas[slot].rule_step_ops[step] = sqlite3_column_int(row, 20 + step * 2);
            encounter->areas[slot].rule_step_guards[step] = sqlite3_column_int(row, 21 + step * 2);
        }
        encounter->areas[slot].rule_pool_base_level = sqlite3_column_int(row, 32);
        encounter->areas[slot].rule_pool_count = sqlite3_column_int(row, 33);
        encounter->areas[slot].rule_pool_sides = sqlite3_column_int(row, 34);
        encounter->areas[slot].rule_pool_bonus = sqlite3_column_int(row, 35);
        encounter->areas[slot].rule_pool_per_slot = sqlite3_column_int(row, 36);
        encounter->areas[slot].rule_second_pool_count = sqlite3_column_int(row, 37);
        encounter->areas[slot].rule_second_pool_sides = sqlite3_column_int(row, 38);
        encounter->areas[slot].rule_second_pool_bonus = sqlite3_column_int(row, 39);
        encounter->areas[slot].rule_second_pool_per_slot = sqlite3_column_int(row, 40);
        encounter->areas[slot].rule_second_damage_type = sqlite3_column_int(row, 41);
        if (!td_cast_origin_load(row, 42, &encounter->areas[slot].origin)
            || (encounter->areas[slot].origin.id[0] && (source || kind != TD_INSECT_PLAGUE))) {
            sqlite3_finalize(row);
            return td_fail(error, "Invalid saved area cast ID.");
        }
        const TdZoneRule *profile = rule_for(kind);
        const TdRuleProgram *trigger = profile
            ? td_rule_find(TD_RULE_AREA_TRIGGER_SPELL, profile->slug) : NULL;
        if (!encounter->areas[slot].rule_snapshot_version && trigger)
            td_area_rule_snapshot_capture(&encounter->areas[slot], trigger);
        else if (encounter->areas[slot].rule_snapshot_version == 1 && trigger) {
            TdAreaEffect *area = &encounter->areas[slot];
            area->rule_pool_base_level = trigger->pool_base_level;
            area->rule_pool_count = trigger->pool.count;
            area->rule_pool_sides = trigger->pool.sides;
            area->rule_pool_bonus = trigger->pool.bonus;
            area->rule_pool_per_slot = trigger->pool.per_slot;
            area->rule_second_pool_count = trigger->second_pool.count;
            area->rule_second_pool_sides = trigger->second_pool.sides;
            area->rule_second_pool_bonus = trigger->second_pool.bonus;
            area->rule_second_pool_per_slot = trigger->second_pool.per_slot;
            area->rule_second_damage_type = trigger->second_damage_type;
            area->rule_snapshot_version = 3;
        } else if (encounter->areas[slot].rule_snapshot_version == 2 && trigger) {
            TdAreaEffect *area = &encounter->areas[slot];
            area->rule_second_pool_count = trigger->second_pool.count;
            area->rule_second_pool_sides = trigger->second_pool.sides;
            area->rule_second_pool_bonus = trigger->second_pool.bonus;
            area->rule_second_pool_per_slot = trigger->second_pool.per_slot;
            area->rule_second_damage_type = trigger->second_damage_type;
            area->rule_snapshot_version = 3;
        }
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE) return td_fail(error, "Could not read saved encounter areas.");
    refresh_area_terrain(encounter);
    return true;
}

static bool save_areas(sqlite3 *db, const TdEncounter *encounter, int first, int limit,
                       const char *sql, TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, sql, error)) return false;
    bool ok = true;
    for (int slot = first; ok && slot < limit; ++slot) {
        const TdAreaEffect *area = &encounter->areas[slot];
        if (!area->kind) continue;
        const int values[] = {slot, area->source, area->kind, area->x, area->y, area->level, area->expires, area->dc,
                              (int)area->entries, (int)area->held, (int)area->burned, area->end_x, area->end_y, area->hot_side,
                              area->rule_snapshot_version, area->rule_roll_timing, area->rule_pool_scope,
                              area->rule_save_numerator, area->rule_save_denominator ? area->rule_save_denominator : 1,
                              area->rule_step_count,
                              area->rule_step_ops[0], area->rule_step_guards[0], area->rule_step_ops[1], area->rule_step_guards[1],
                              area->rule_step_ops[2], area->rule_step_guards[2], area->rule_step_ops[3], area->rule_step_guards[3],
                              area->rule_step_ops[4], area->rule_step_guards[4], area->rule_step_ops[5], area->rule_step_guards[5],
                              area->rule_pool_base_level, area->rule_pool_count, area->rule_pool_sides,
                              area->rule_pool_bonus, area->rule_pool_per_slot,
                              area->rule_second_pool_count, area->rule_second_pool_sides,
                              area->rule_second_pool_bonus, area->rule_second_pool_per_slot,
                              area->rule_second_damage_type};
        int count = sqlite3_bind_parameter_count(row);
        if (slot < TD_FIGHTERS_MAX) {
            td_bind_text(row, count, area->origin.id[0] ? area->origin.id : NULL);
            --count;
        }
        for (int i = 0; i < count; ++i) sqlite3_bind_int(row, i + 1, values[i]);
        ok = td_step_done(db, row, error);
        sqlite3_reset(row);
    }
    sqlite3_finalize(row);
    return ok;
}

bool td_areas_save(sqlite3 *db, const TdEncounter *encounter, TdError *error)
{
    return td_execute(db, "DELETE FROM encounter_cloud WHERE encounter_id=1;"
                          "DELETE FROM encounter_hazard WHERE encounter_id=1;", error)
        && save_areas(db, encounter, 0, encounter->count,
                      "INSERT INTO encounter_cloud VALUES(1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19,?20,?21,?22,?23,?24,?25,?26,?27,?28,?29,?30,?31,?32,?33,?34,?35,?36,?37,?38,?39,?40,?41,?42,?43)", error)
        && save_areas(db, encounter, TD_FIGHTERS_MAX, TD_AREA_LIMIT,
                      "INSERT INTO encounter_hazard VALUES(1,?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)", error);
}

static bool record_area(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                        const TdAreaEffect *area, const char *event, const char *detail, TdError *error)
{
    const TdZoneRule *rule = rule_for(area->kind);
    int source = area->source;
    const char *id = source ? encounter->fighters[source].npc.id : state->actor.id;
    bool ground = rule->independent || (rule->move_cost > 1 && !rule->obscures) || rule->wall_length;
    char *events = ground ? dice->hazard_events : dice->cloud_events;
    size_t capacity = ground ? sizeof dice->hazard_events : sizeof dice->cloud_events;
    size_t event_index = ground ? dice->hazard_event_count : dice->cloud_event_count;
    size_t used = strlen(events), left = capacity - used;
    bool item_slick = area->kind == TD_GREASE_AREA && !area->level;
    bool spell = (rule->min_level && !item_slick) || area->kind == TD_BURNING_WEB_AREA;
    const char *name_key = spell ? "spell" : "item";
    const char *actor_key = spell ? "caster" : "placer";
    char geometry[80] = "";
    char origin[TD_ORIGIN_JSON_SIZE];
    td_cast_origin_json(&area->origin, origin);
    if (rule->wall_length)
        snprintf(geometry, sizeof geometry, ",\"end\":[%d,%d],\"hot_side\":%d", area->end_x, area->end_y, area->hot_side);
    int written = snprintf(events + used, left,
        "%s{\"type\":\"%s\",\"%s\":\"%s\",\"%s\":\"%s\",\"x\":%d,\"y\":%d,\"slot_level\":%d%s%s%s}",
        used ? "," : "", event, name_key, item_slick ? "slick" : rule->slug, actor_key, id, area->x, area->y,
        area->level, origin, geometry, detail);
    if (ground) dice->hazard_extra_bytes += strlen(origin);
    if (written < 0 || (size_t)written >= left
        || (ground && used + (size_t)written >= TD_EVENT_BYTES + dice->hazard_extra_bytes))
        return td_fail(error, "Could not record the area event.");
    if (dice->receipt_owner.active
        && !td_receipt_ownership_add(dice, dice->receipt_owner.ref,
            (TdReceiptRef){ground ? TD_RECEIPT_HAZARD_EVENT : TD_RECEIPT_CLOUD_EVENT, event_index}, error))
        return false;
    if (ground) ++dice->hazard_event_count;
    else ++dice->cloud_event_count;
    return true;
}

static bool area_hit_on_placement(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                  int slot, TdError *error);

bool td_area_place(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int source,
                   TdAreaEffect area, TdError *error)
{
    const TdZoneRule *rule = rule_for(area.kind);
    int slot = source;
    if (rule->independent) {
        slot = TD_FIGHTERS_MAX;
        while (slot < TD_AREA_LIMIT && encounter->areas[slot].kind) ++slot;
        if (slot == TD_AREA_LIMIT) return td_fail(error, "There is no room for another persistent ground hazard.");
    } else if (!source) {
        state->concentration = (TdConcentration)area.kind;
        state->concentration_until = area.expires;
    }
    area.source = source;
    encounter->areas[slot] = area;
    refresh_area_terrain(encounter);
    const TdZoneRule *definition = rule_for(area.kind);
    bool ground = definition->independent || (definition->move_cost > 1 && !definition->obscures)
        || definition->wall_length;
    size_t event_index = ground ? dice->hazard_event_count : dice->cloud_event_count;
    if (!record_area(state, encounter, dice, &area, "created", "", error)) return false;
    TdReceiptOwnerState previous = td_receipt_owner_enter(dice,
        (TdReceiptRef){ground ? TD_RECEIPT_HAZARD_EVENT : TD_RECEIPT_CLOUD_EVENT, event_index});
    bool ok = area_hit_on_placement(state, encounter, dice, slot, error)
        && td_areas_disperse(state, encounter, dice, error);
    td_receipt_owner_leave(dice, previous);
    return ok;
}

static const char *fighter_id(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    return seat ? encounter->fighters[seat].npc.id : state->actor.id;
}

/* Only restraining areas own holds. Burning Web uses the same bits to
   remember damage triggers. Keep the release on its existing cause event. */
static bool release_area_holds(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                               TdAreaEffect *area, unsigned targets, const char *event,
                               const char *detail, TdError *error)
{
    unsigned released = rule_for(area->kind)->restrains ? area->held & targets : 0;
    if (!released) return record_area(state, encounter, dice, area, event, detail, error);

    area->held &= ~released;
    char fields[160 + TD_HOLD_RELEASE_BYTES];
    int written = snprintf(fields, sizeof fields, "%s,\"released_holds\":[", detail);
    if (written < 0 || (size_t)written >= sizeof fields)
        return td_fail(error, "Could not record released area holds.");
    size_t used = (size_t)written;
    /* The encounter count can already be zero during teardown. */
    for (int seat = 0; seat < TD_FIGHTERS_MAX; ++seat) {
        if (!(released & (1u << seat))) continue;
        released &= ~(1u << seat);
        written = snprintf(fields + used, sizeof fields - used,
                           "{\"target\":\"%s\",\"still_restrained\":%s}%c",
                           fighter_id(state, encounter, seat), td_restrained(encounter, seat) ? "true" : "false",
                           released ? ',' : ']');
        if (written < 0 || (size_t)written >= sizeof fields - used)
            return td_fail(error, "Could not record released area holds.");
        used += (size_t)written;
    }
    dice->hazard_extra_bytes += used - strlen(detail);
    return record_area(state, encounter, dice, area, event, fields, error);
}

bool td_area_end(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int slot,
                  const char *event, TdError *error)
{
    TdAreaEffect *area = &encounter->areas[slot];
    if (!area->kind) return true;
    const TdZoneRule *definition = rule_for(area->kind);
    bool ground = definition->independent || (definition->move_cost > 1 && !definition->obscures)
        || definition->wall_length;
    size_t event_index = ground ? dice->hazard_event_count : dice->cloud_event_count;
    if (!release_area_holds(state, encounter, dice, area, area->held, event, "", error)) return false;
    TdReceiptOwnerState previous = td_receipt_owner_enter(dice,
        (TdReceiptRef){ground ? TD_RECEIPT_HAZARD_EVENT : TD_RECEIPT_CLOUD_EVENT, event_index});
    bool ok = area->kind != TD_GREASE_AREA
        || td_rule_slick_ended(state, encounter, dice, area, event, error);
    td_receipt_owner_leave(dice, previous);
    if (!ok) return false;
    if (!slot && (int)state->concentration == area->kind) td_end_concentration(state);
    *area = (TdAreaEffect){0};
    refresh_area_terrain(encounter);
    return true;
}

bool td_area_restrained(const TdEncounter *encounter, int seat)
{
    unsigned bit = 1u << seat;
    for (int source = 0; source < encounter->count; ++source)
        if (encounter->areas[source].held & bit) return true;
    return false;
}

static TdEdge area_check_edge(const TdPlayState *state, const TdEncounter *encounter, int seat,
                              TdAbility ability, bool check)
{
    TdConcentration size = td_size_effect(state, seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR,
                                         fighter_id(state, encounter, seat));
    bool advantage = ability == TD_STR && (size == TD_ENLARGED
        || (check && !seat && td_active_concentration(state) == TD_BULL_STRENGTH));
    bool disadvantage = td_combat_heavy_load(state, encounter, seat) || (ability == TD_STR && size == TD_REDUCED)
        || (check ? td_fear_in_sight(encounter, seat) || td_mark_check(state, encounter, seat, ability) : td_condition_save_edge(encounter, seat, ability) == TD_DISADVANTAGE);
    return advantage == disadvantage ? TD_NORMAL : advantage ? TD_ADVANTAGE : TD_DISADVANTAGE;
}

bool td_area_break_free(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, const char *request,
                        TdError *error)
{
    char source_id[TD_MAX_ACTOR_ID + 1] = "";
    size_t length = strcspn(request, " ");
    if (length >= sizeof source_id) return td_fail(error, "Name the caster by ID.");
    const char *ability_name = request + length;
    ability_name += strspn(ability_name, " ");
    if (!strcmp(request, "--str") || !strcmp(request, "--dex")) ability_name = request + 2;
    else memcpy(source_id, request, length);
    if (*ability_name && strcmp(ability_name, "str") && strcmp(ability_name, "dex"))
        return td_fail(error, "Use break-free [CASTER_ID] [str|dex].");
    int seat = encounter->turn;
    unsigned bit = 1u << seat;
    TdAreaEffect *hold = NULL;
    for (int source = 0; source < encounter->count; ++source) {
        TdAreaEffect *area = &encounter->areas[source];
        if (!(area->held & bit) || (*source_id && strcmp(source_id, fighter_id(state, encounter, source)))) continue;
        if (!hold || area->dc > hold->dc) hold = area;
    }
    if (!hold) return td_fail(error, "No area from that caster is holding this combatant.");
    bool dexterity_escape = rule_for(hold->kind)->dexterity_escape;
    TdAbility ability = TD_STR;
    if (!strcmp(ability_name, "dex")) {
        if (!dexterity_escape) return td_fail(error, "This spell requires a Strength check to break free.");
        ability = TD_DEX;
    } else if (!*ability_name && dexterity_escape
               && td_fighter_check_modifier(state, encounter, seat, TD_DEX)
                  > td_fighter_check_modifier(state, encounter, seat, TD_STR)) {
        ability = TD_DEX;
    }
    int total;
    bool escaped;
    if (!td_resolve_save(dice, td_fighter_check_modifier(state, encounter, seat, ability), hold->dc,
                         area_check_edge(state, encounter, seat, ability, true), &total, &escaped, error)) return false;
    encounter->action_spent = true;
    char detail[160];
    snprintf(detail, sizeof detail, ",\"target\":\"%s\",\"check\":\"%s\",\"total\":%d,\"dc\":%d,\"escaped\":%s",
             fighter_id(state, encounter, seat), ability == TD_DEX ? "dex" : "str", total, hold->dc, escaped ? "true" : "false");
    if (!release_area_holds(state, encounter, dice, hold, escaped ? bit : 0, "break-free", detail, error)) return false;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s %s %s (%d vs DC %d).",
             seat ? encounter->fighters[seat].npc.name : state->actor.name, escaped ? "breaks free of" : "struggles against",
             td_concentration_name((TdConcentration)hold->kind), total, hold->dc);
    return true;
}

bool td_areas_burn_web(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat, TdError *error)
{
    const TdFighter *target = &encounter->fighters[seat];
    int x = target->x, y = target->y, caster = -1;
    for (int source = 0; source < encounter->count; ++source) {
        TdAreaEffect *area = &encounter->areas[source];
        if (area->kind != TD_WEB) continue;
        bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        area_tiles(encounter, area, cells);
        if (!cells[y - 1][x - 1]) continue;
        if (caster < 0) caster = source;
        int width = rule_for(area->kind)->square_size;
        area->burned |= 1u << ((y - area->y) * width + x - area->x);
        char detail[120];
        snprintf(detail, sizeof detail, ",\"target\":\"%s\",\"square\":[%d,%d]",
                 fighter_id(state, encounter, seat), x, y);
        if (!release_area_holds(state, encounter, dice, area, 1u << seat, "web-burned", detail, error)) return false;
        cells[y - 1][x - 1] = false;
        bool remains = false;
        for (int row = area->y; row < area->y + width && row <= TD_BOARD_HEIGHT; ++row)
            for (int col = area->x; col < area->x + width && col <= TD_BOARD_WIDTH; ++col)
                remains |= cells[row - 1][col - 1];
        if (!remains && !td_area_end(state, encounter, dice, source, "burned-away", error)) return false;
    }
    if (caster < 0) return true;
    refresh_area_terrain(encounter);
    for (int slot = TD_FIGHTERS_MAX; slot < TD_AREA_LIMIT; ++slot) {
        const TdAreaEffect *area = &encounter->areas[slot];
        if (area->kind == TD_BURNING_WEB_AREA && area->x == x && area->y == y) return true;
    }
    TdAreaEffect fire = {.kind = TD_BURNING_WEB_AREA, .x = x, .y = y,
        .expires = state->seconds + rule_for(TD_BURNING_WEB_AREA)->duration};
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used, " The web at %d,%d burns away.", x, y);
    return td_area_place(state, encounter, dice, caster, fire, error);
}

bool td_areas_prune(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    for (int slot = 0; slot < TD_AREA_LIMIT; ++slot) {
        const TdAreaEffect *area = &encounter->areas[slot];
        if (!area->kind) continue;
        const char *event = NULL;
        if (!encounter->count) event = slot < TD_FIGHTERS_MAX ? "source-left" : "encounter-ended";
        else if (slot < TD_FIGHTERS_MAX && (!encounter->fighters[slot].active || (!slot && !state->hp)))
            event = "source-left";
        else if (area->expires && area->expires <= state->seconds) event = "expired";
        else if (!slot && (int)td_active_concentration(state) != area->kind) event = "concentration-ended";
        if (event && !td_area_end(state, encounter, dice, slot, event, error)) return false;
    }
    return true;
}

bool td_areas_disperse(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    TdWindArea wind = td_wind_area(state, encounter);
    if (!wind.active) return true;
    for (int source = 0; source < encounter->count; ++source) {
        TdAreaEffect *cloud = &encounter->areas[source];
        const TdZoneRule *spell = rule_for(cloud->kind);
        if (!spell || !spell->dispersible) continue;
        bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        area_tiles(encounter, cloud, cells);
        bool crossed = false;
        for (int y = 0; !crossed && y < TD_BOARD_HEIGHT; ++y) {
            for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
                if (wind.cells[y][x] && cells[y][x]) {
                    crossed = true;
                    break;
                }
            }
        }
        if (!crossed) continue;
        size_t used = strlen(dice->reactions);
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " Gust of Wind disperses %s.",
                 td_concentration_name(cloud->kind));
        if (!td_area_end(state, encounter, dice, source, "dispersed", error)) return false;
    }
    return true;
}

static bool stinking_cloud_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                int source, int seat, TdError *error)
{
    const TdFighter *target = &encounter->fighters[seat];
    int dc = encounter->areas[source].dc;
    bool immune = td_petrified(encounter, seat)
        || (seat && ((target->npc.defenses >> (2 * TD_POISON)) & 3u) == TD_IMMUNITY);
    bool saved = immune;
    int total = 0;
    if (!immune && !td_combat_save(state, encounter, seat, dice,
        td_fighter_save_modifier(state, encounter, seat, TD_CON),
        dc, TD_NORMAL, &total, &saved, error)) return false;
    if (!saved && !encounter->action_spent) {
        encounter->action_spent = true;
        size_t used = strlen(dice->reactions);
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s spends the action retching.",
                 seat ? target->npc.name : state->actor.name);
    }
    char save[192], rolled[24] = "null";
    if (!immune) snprintf(rolled, sizeof rolled, "%d", total);
    snprintf(save, sizeof save, ",\"target\":\"%s\",\"total\":%s,\"dc\":%d,\"saved\":%s,\"immune\":%s",
             seat ? target->npc.id : state->actor.id, rolled, dc, saved ? "true" : "false", immune ? "true" : "false");
    return record_area(state, encounter, dice, &encounter->areas[source], "turn-start-save", save, error);
}

static bool can_hit(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    return encounter->fighters[seat].active && (seat || state->death_failures < 3);
}

static int roll_area_damage(const TdZoneRule *spell, const TdAreaEffect *area, TdPlayDice *dice, TdError *error);
static int apply_area_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                             const TdAreaEffect *area, const TdZoneRule *spell, int seat, int amount, TdError *error);

/* Damage may have ended concentration before the save resolves. */
static bool attach_area_hold(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                             TdAreaEffect *area, int kind, int seat)
{
    unsigned bit = 1u << seat;
    if (area->kind != kind || (area->held & bit) || !can_hit(state, encounter, seat)) return false;
    area->held |= bit;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s is restrained by %s.",
             seat ? encounter->fighters[seat].npc.name : state->actor.name,
             td_concentration_name((TdConcentration)kind));
    return true;
}

static bool restrain_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdAreaEffect *area,
                          const TdZoneRule *rule, int seat, const char *moment, TdError *error)
{
    unsigned bit = 1u << seat;
    if (area->held & bit) return true;
    bool rolled = (seat || state->hp) && !td_incapacitated(encounter, seat);
    bool saved = false;
    int total = 0;
    if (rolled && !td_combat_save(state, encounter, seat, dice,
        td_fighter_save_modifier(state, encounter, seat, rule->save), area->dc,
        area_check_edge(state, encounter, seat, rule->save, false), &total, &saved, error))
        return false;
    TdAreaEffect snapshot = *area;
    int pool = 0, damage = 0;
    if (!saved && rule->damage_dice) {
        pool = roll_area_damage(rule, &snapshot, dice, error);
        if (pool < 0) return false;
        damage = apply_area_damage(state, encounter, dice, &snapshot, rule, seat, pool, error);
        if (damage < 0) return false;
    }
    bool held = !saved && attach_area_hold(state, encounter, dice, area, snapshot.kind, seat);
    char detail[272], face[24] = "null";
    if (rolled) snprintf(face, sizeof face, "%d", total);
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"save\":\"%s\",\"total\":%s,\"dc\":%d,\"saved\":%s,\"restrained\":%s",
             fighter_id(state, encounter, seat), moment, rule->save == TD_STR ? "str" : "dex", face, snapshot.dc,
             saved ? "true" : "false", held ? "true" : "false");
    if (rule->damage_dice) {
        size_t used = strlen(detail);
        snprintf(detail + used, sizeof detail - used,
                 ",\"rolled_damage\":%d,\"damage\":%d,\"damage_type\":\"%s\"", pool, damage, rule->damage_name);
    }
    return record_area(state, encounter, dice, &snapshot, "restraint-save", detail, error);
}

static bool prone_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, const TdAreaEffect *area,
                       int seat, const char *moment, TdError *error)
{
    TdFighter *target = &encounter->fighters[seat];
    bool sleet = area->kind == TD_SLEET_STORM;
    bool concentrating = sleet && td_fighter_concentrating(state, encounter, seat);
    if (!sleet && target->prone) return true;
    bool dex_rolled, fell;
    int dex = 0, con = 0;
    bool steady = false, held = false;
    const TdRuleProgram *rule = area->kind == TD_GREASE_AREA
        ? td_rule_find(TD_RULE_AREA_EXPOSURE, "slick-v1") : NULL;
    if (rule) {
        TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = area->source,
                             .target = seat, .trigger = moment, .area = *area};
        if (!td_rule_execute(rule, &frame, error)) return false;
        dex_rolled = frame.save_rolled;
        dex = frame.save_total;
        fell = frame.fell;
    } else {
        dex_rolled = !target->prone && (seat || state->hp) && !td_incapacitated(encounter, seat);
        TdEdge edge = td_combat_heavy_load(state, encounter, seat) ? TD_DISADVANTAGE
            : td_condition_save_edge(encounter, seat, TD_DEX);
        if (dex_rolled && !td_combat_save(state, encounter, seat, dice,
            td_fighter_save_modifier(state, encounter, seat, TD_DEX),
            area->dc, edge, &dex, &steady, error)) return false;
        fell = !target->prone && !steady;
        target->prone |= fell;
    }
    TdEdge con_edge = td_combat_heavy_load(state, encounter, seat) ? TD_DISADVANTAGE : TD_NORMAL;
    if (concentrating && !td_combat_save(state, encounter, seat, dice,
        td_fighter_save_modifier(state, encounter, seat, TD_CON),
        area->dc, con_edge, &con, &held, error)) return false;

    bool dropped = concentrating && !held;
    const char *name = seat ? target->npc.name : state->actor.name;
    size_t used = strlen(dice->reactions);
    if (fell || dropped)
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s %s%s in %s.",
                 name, fell ? "falls prone" : "", fell && dropped ? " and loses concentration"
                    : dropped ? "loses concentration" : "",
                 sleet ? "the sleet" : area->kind == TD_GREASE_AREA
                     ? (area->level ? "the grease" : "the slick") : "the ball bearings");
    char dex_value[24] = "null", con_value[24] = "null", detail[256];
    if (dex_rolled) snprintf(dex_value, sizeof dex_value, "%d", dex);
    if (concentrating) snprintf(con_value, sizeof con_value, "%d", con);
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"dc\":%d,\"dex_total\":%s,\"fell\":%s,"
             "\"con_total\":%s,\"concentration_lost\":%s",
             seat ? target->npc.id : state->actor.id, moment, area->dc, dex_value, fell ? "true" : "false",
             con_value, dropped ? "true" : "false");
    if (!record_area(state, encounter, dice, area, sleet ? "sleet-save" : "hazard-save", detail, error)) return false;
    if (dropped) {
        if (!td_condition_end_source(state, encounter, dice, seat, "condition-concentration-ended", error)) return false;
        if (!seat) td_end_concentration(state);
    }
    return true;
}

static int roll_area_damage(const TdZoneRule *spell, const TdAreaEffect *cloud, TdPlayDice *dice, TdError *error)
{
    int pool = 0, count = spell->damage_dice + spell->dice_per_slot * (cloud->level - spell->min_level);
    for (int die = 0; die < count; ++die) {
        int face = td_play_die(dice, spell->damage_sides, error);
        if (!face) return -1;
        pool += face;
    }
    return pool;
}

static int apply_area_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                             const TdAreaEffect *cloud, const TdZoneRule *spell, int seat, int dealt,
                             TdError *error)
{
    const TdFighter *target = &encounter->fighters[seat];
    if (spell->damage == TD_POISON && td_petrified(encounter, seat)) dealt = 0;
    size_t used = strlen(dice->reactions);
    dealt = td_encounter_delayed_damage(state, encounter, dice, seat, dealt, spell->damage, error);
    if (dealt < 0) return -1;
    char note[256];
    const char *name = cloud->kind == TD_CALTROPS_AREA ? "caltrops"
        : cloud->kind == TD_BURNING_WEB_AREA ? "burning web" : td_concentration_name((TdConcentration)cloud->kind);
    snprintf(note, sizeof note, " %s takes %d %s damage from %s.",
             seat ? target->npc.name : state->actor.name, dealt, spell->damage_name, name);
    /* Keep the hit and its concentration consequences together in the transcript. */
    size_t note_size = strlen(note);
    size_t tail_size = strlen(dice->reactions + used) + 1;
    if (used + note_size + tail_size > sizeof dice->reactions) {
        td_fail(error, "Could not record the area damage in the journal.");
        return -1;
    }
    memmove(dice->reactions + used + note_size, dice->reactions + used, tail_size);
    memcpy(dice->reactions + used, note, note_size);
    return dealt;
}

static bool restore_trigger_rule(const TdAreaEffect *area, const TdZoneRule *spell,
                                 TdRuleProgram *rule, TdError *error)
{
    const TdRuleProgram *base = td_rule_find(TD_RULE_AREA_TRIGGER_SPELL, spell->slug);
    if (!td_area_rule_snapshot_restore(area, base, rule, error)) return false;
    if (area->level < spell->min_level || area->level > 9)
        return td_fail(error, "The saved area trigger slot is invalid.");

    /* An omitted pool uses native dice. A partial group is never a fallback. */
    if ((!rule->pool.count && (rule->pool_base_level || rule->pool.sides || rule->pool.bonus
                               || rule->pool.per_slot || rule->second_pool.count))
        || (!rule->second_pool.count && (rule->second_pool.sides || rule->second_pool.bonus
                                         || rule->second_pool.per_slot || rule->second_damage_type)))
        return td_fail(error, "The saved area trigger pool is incomplete.");
    if (!rule->pool.count) return true;

    /* Older compilers checked only the upper endpoint. Scaling is nonnegative,
       so checking both endpoints covers every legal slot, even on an upcast. */
    int low = spell->min_level - rule->pool_base_level, high = 9 - rule->pool_base_level;
    if (rule->pool.sides < 2 || rule->pool.count + low * rule->pool.per_slot < 1
        || (rule->second_pool.count && (rule->second_pool.sides < 2
            || rule->second_pool.count + low * rule->second_pool.per_slot < 1))
        || rule->pool.count + rule->second_pool.count
           + high * (rule->pool.per_slot + rule->second_pool.per_slot) > TD_GAME_DICE_MAX)
        return td_fail(error, "The saved area trigger pool is invalid for the legal slot range.");
    return true;
}

/* Cast, entry and later turns use the same slot and restored rule. Holding
   a target skips the new save, but does not change either damage pool. */
static void bind_trigger_pools(TdRuleFrame *frame, const TdZoneRule *spell)
{
    const TdRuleProgram *rule = frame->area_rule;
    if (!rule->pool.count) {
        frame->count = spell->damage_dice + spell->dice_per_slot * (frame->level - spell->min_level);
        frame->sides = spell->damage_sides;
        return;
    }
    int extra = frame->level - rule->pool_base_level;
    frame->count = rule->pool.count + rule->pool.per_slot * extra;
    frame->sides = rule->pool.sides;
    frame->bonus = rule->pool.bonus;
    if (rule->second_pool.count) {
        frame->second_count = rule->second_pool.count + rule->second_pool.per_slot * extra;
        frame->second_sides = rule->second_pool.sides;
        frame->second_bonus = rule->second_pool.bonus;
    }
}

static bool apply_trigger_damage(TdRuleFrame *frame, const TdAreaEffect *area,
                                 const TdZoneRule *spell, TdError *error)
{
    TdSpellSaveTarget *hit = frame->spell_save;
    int numerator = frame->area_rule->save_success_numerator;
    int denominator = frame->area_rule->save_success_denominator;
    if (!frame->second_count) {
        int amount = hit->saved ? frame->amount * numerator / denominator : frame->amount;
        hit->damage = apply_area_damage(frame->state, frame->encounter, frame->dice, area,
                                        spell, frame->target, amount, error);
        return hit->damage >= 0;
    }
    int first = hit->pool, second = hit->second_pool;
    TdDamageType second_type = frame->area_rule->second_damage_type;
    if (spell->damage == TD_POISON && td_petrified(frame->encounter, frame->target)) first = 0;
    if (second_type == TD_POISON && td_petrified(frame->encounter, frame->target)) second = 0;
    TdDamagePart parts[2] = {{first, spell->damage}, {second, second_type}};
    int resolved[2] = {0}, total = 0;
    char note[256] = "";
    if (!td_resolve_damage_event(frame->state, frame->encounter, frame->dice, frame->target,
            parts, 2, hit->saved, numerator, denominator, false, resolved, &total,
            note, sizeof note, error)) return false;
    size_t used = strlen(frame->dice->reactions);
    const TdFighter *target = &frame->encounter->fighters[frame->target];
    char added[256];
    snprintf(added, sizeof added, " %s takes %d damage from %s.",
             frame->target ? target->npc.name : frame->state->actor.name, total,
             td_concentration_name((TdConcentration)area->kind));
    if (used + strlen(added) + strlen(note) + 1 > sizeof frame->dice->reactions)
        return td_fail(error, "Could not record the area damage in the journal.");
    strcat(frame->dice->reactions, added);
    strcat(frame->dice->reactions, note);
    hit->damage = total;
    hit->second_damage = resolved[1];
    return true;
}

static bool damage_on_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                              const TdAreaEffect *cloud, const TdZoneRule *spell, int seat, int pool,
                              const char *moment, bool initial, TdError *error)
{
    const TdFighter *target = &encounter->fighters[seat];
    bool dex = spell->save == TD_DEX;
    bool rolled = !dex || ((seat || state->hp) && !td_incapacitated(encounter, seat));
    TdEdge edge = dex && td_combat_heavy_load(state, encounter, seat) ? TD_DISADVANTAGE
        : td_condition_save_edge(encounter, seat, spell->save);
    int cover = initial && dex ? td_board_cover_from_point(encounter, cloud->x, cloud->y, seat) : 0;
    int total = 0;
    bool saved = false;
    if (rolled && !td_combat_save(state, encounter, seat, dice,
        td_fighter_save_modifier(state, encounter, seat, spell->save) + cover,
        cloud->dc, edge, &total, &saved, error)) return false;
    if (pool < 0) {
        pool = roll_area_damage(spell, cloud, dice, error);
        if (pool < 0) return false;
    }
    int dealt = saved ? pool / 2 : pool;
    dealt = apply_area_damage(state, encounter, dice, cloud, spell, seat, dealt, error);
    if (dealt < 0) return false;
    char detail[320], face[24] = "null";
    if (rolled) snprintf(face, sizeof face, "%d", total);
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"save\":\"%s\",\"total\":%s,\"dc\":%d,\"saved\":%s,"
             "\"rolled_damage\":%d,\"damage\":%d,\"damage_type\":\"%s\"",
             seat ? target->npc.id : state->actor.id, moment, dex ? "dex" : "con", face, cloud->dc,
             saved ? "true" : "false", pool, dealt, spell->damage_name);
    return record_area(state, encounter, dice, cloud, "damage", detail, error);
}

typedef struct {
    TdAreaEffect area;
    const TdZoneRule *spell;
    int only_seat;
    const char *moment;
} TdAreaTriggerContext;

typedef struct {
    TdAreaEffect area;
    const TdZoneRule *spell;
    int slot, only_seat;
    bool held_turn_start;
    const char *moment;
} TdBlackTentaclesContext;

static bool select_black_tentacles_targets(TdRuleFrame *frame, TdError *error)
{
    const TdBlackTentaclesContext *context = frame->rule_context;
    bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    if (!context->held_turn_start) area_tiles(frame->encounter, &context->area, cells);
    for (int seat = 0; seat < frame->encounter->count; ++seat) {
        const TdFighter *target = &frame->encounter->fighters[seat];
        unsigned bit = 1u << seat;
        bool held = (context->area.held & bit) != 0;
        if ((context->only_seat >= 0 && seat != context->only_seat)
            || !can_hit(frame->state, frame->encounter, seat)
            || (context->held_turn_start ? !held : held)
            || (!context->held_turn_start && !cells[target->y - 1][target->x - 1])) continue;
        if (frame->area_target_count >= TD_FIGHTERS_MAX)
            return td_fail(error, "Black Tentacles target selection exceeded the encounter limit.");
        size_t index = frame->area_target_count++;
        frame->area_targets[index] = seat;
        TdSpellSaveTarget *hit = &frame->dice->area_cast.hits[index];
        hit->target.kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(hit->target.id, sizeof hit->target.id, "%s", fighter_id(frame->state, frame->encounter, seat));
    }
    frame->dice->area_cast.hit_count = frame->area_target_count;
    return true;
}

static bool roll_black_tentacles_save(TdRuleFrame *frame, TdError *error)
{
    const TdBlackTentaclesContext *context = frame->rule_context;
    TdSpellSaveTarget *hit = frame->spell_save;
    if (context->held_turn_start) return true;
    hit->rolled = (frame->target || frame->state->hp) && !td_incapacitated(frame->encounter, frame->target);
    if (!hit->rolled) return true;
    return td_combat_save(frame->state, frame->encounter, frame->target, frame->dice,
        td_fighter_save_modifier(frame->state, frame->encounter, frame->target, context->spell->save),
        context->area.dc, area_check_edge(frame->state, frame->encounter, frame->target,
        context->spell->save, false),
        &hit->total, &hit->saved, error);
}

static bool resolve_black_tentacles_damage(TdRuleFrame *frame, TdError *error)
{
    const TdBlackTentaclesContext *context = frame->rule_context;
    /* A failed-save guard can skip the roll entirely. */
    return !frame->spell_save->pool_group_count
        || apply_trigger_damage(frame, &context->area, context->spell, error);
}

static bool resolve_black_tentacles_restraint(TdRuleFrame *frame, TdError *error)
{
    const TdBlackTentaclesContext *context = frame->rule_context;
    TdSpellSaveTarget *hit = frame->spell_save;
    const TdFighter *target = &frame->encounter->fighters[frame->target];
    unsigned bit = 1u << frame->target;
    TdAreaEffect *area = &frame->encounter->areas[context->slot];
    if (context->held_turn_start) {
        frame->restraint_active = area->kind == context->area.kind && (area->held & bit) != 0;
        char detail[224];
        snprintf(detail, sizeof detail,
                 ",\"target\":\"%s\",\"trigger\":\"turn-start\",\"square\":[%d,%d],"
                 "\"rolled_damage\":%d,\"damage\":%d,\"damage_type\":\"%s\"",
                 fighter_id(frame->state, frame->encounter, frame->target), target->x, target->y,
                 hit->pool, hit->damage, context->spell->damage_name);
        return record_area(frame->state, frame->encounter, frame->dice, &context->area, "damage", detail, error);
    }
    frame->restraint_applied = !hit->saved && attach_area_hold(frame->state, frame->encounter, frame->dice,
                                                               area, context->area.kind, frame->target);
    frame->restraint_active = area->kind == context->area.kind && (area->held & bit) != 0;
    char total[24] = "null";
    if (hit->rolled) snprintf(total, sizeof total, "%d", hit->total);
    char detail[288];
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"save\":\"dex\",\"total\":%s,"
             "\"dc\":%d,\"saved\":%s,\"restrained\":%s,\"rolled_damage\":%d,\"damage\":%d,"
             "\"damage_type\":\"%s\"",
             fighter_id(frame->state, frame->encounter, frame->target), context->moment, total, context->area.dc,
             hit->saved ? "true" : "false", frame->restraint_active ? "true" : "false",
             hit->pool, hit->damage, context->spell->damage_name);
    return record_area(frame->state, frame->encounter, frame->dice, &context->area, "restraint-save", detail, error);
}

static bool black_tentacles_exposure(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                     int slot, const TdZoneRule *spell, int only_seat,
                                     const char *moment, bool held_turn_start, TdError *error)
{
    TdBlackTentaclesContext context = {.area = encounter->areas[slot], .spell = spell, .slot = slot,
        .only_seat = only_seat, .held_turn_start = held_turn_start, .moment = moment};
    TdRuleProgram pinned_rule;
    if (!restore_trigger_rule(&context.area, spell, &pinned_rule, error)) return false;
    TdAreaCast enclosing_cast = dice->area_cast;
    dice->area_cast = (TdAreaCast){.spell = spell->slug, .damage_type = spell->damage_name,
        .second_type = pinned_rule.second_pool.count ? pinned_rule.second_damage_name : NULL,
        .save_ability = "dex", .dc = context.area.dc, .level = context.area.level};
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice,
        .source = context.area.source, .target = -1, .level = context.area.level,
        .rule_context = &context, .area_rule = &pinned_rule,
        .select_area_targets = select_black_tentacles_targets,
        .roll_area_save = roll_black_tentacles_save, .resolve_area_damage = resolve_black_tentacles_damage,
        .resolve_area_restraint = resolve_black_tentacles_restraint};
    bind_trigger_pools(&frame, spell);
    bool resolved = td_rule_execute(&pinned_rule, &frame, error);
    dice->area_cast = enclosing_cast;
    return resolved;
}

typedef struct {
    TdAreaEffect area;
    const TdZoneRule *spell;
    int slot, only_seat;
    const char *moment;
} TdRestraintExposureContext;

static bool select_area_restraint_targets(TdRuleFrame *frame, TdError *error)
{
    const TdRestraintExposureContext *context = frame->rule_context;
    bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    area_tiles(frame->encounter, &context->area, cells);
    for (int seat = 0; seat < frame->encounter->count; ++seat) {
        const TdFighter *target = &frame->encounter->fighters[seat];
        if ((context->only_seat >= 0 && seat != context->only_seat)
            || !can_hit(frame->state, frame->encounter, seat)
            || (context->area.held & (1u << seat))
            || !cells[target->y - 1][target->x - 1]) continue;
        if (frame->area_target_count >= TD_FIGHTERS_MAX)
            return td_fail(error, "Area restraint target selection exceeded the encounter limit.");
        size_t index = frame->area_target_count++;
        frame->area_targets[index] = seat;
        TdSpellSaveTarget *hit = &frame->dice->area_cast.hits[index];
        hit->target.kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(hit->target.id, sizeof hit->target.id, "%s", fighter_id(frame->state, frame->encounter, seat));
    }
    frame->dice->area_cast.hit_count = frame->area_target_count;
    (void)error;
    return true;
}

static bool roll_area_restraint_save(TdRuleFrame *frame, TdError *error)
{
    const TdRestraintExposureContext *context = frame->rule_context;
    TdSpellSaveTarget *hit = frame->spell_save;
    hit->rolled = (frame->target || frame->state->hp) && !td_incapacitated(frame->encounter, frame->target);
    if (!hit->rolled) return true;
    return td_combat_save(frame->state, frame->encounter, frame->target, frame->dice,
        td_fighter_save_modifier(frame->state, frame->encounter, frame->target, context->spell->save),
        context->area.dc, area_check_edge(frame->state, frame->encounter, frame->target,
        context->spell->save, false),
        &hit->total, &hit->saved, error);
}

static bool resolve_area_restraint(TdRuleFrame *frame, TdError *error)
{
    const TdRestraintExposureContext *context = frame->rule_context;
    const TdSpellSaveTarget *hit = frame->spell_save;
    unsigned bit = 1u << frame->target;
    TdAreaEffect *area = &frame->encounter->areas[context->slot];
    frame->restraint_applied = !hit->saved && attach_area_hold(frame->state, frame->encounter, frame->dice,
                                                               area, context->spell->kind, frame->target);
    frame->restraint_active = area->kind == context->spell->kind && (area->held & bit) != 0;
    char total[24] = "null", detail[224];
    if (hit->rolled) snprintf(total, sizeof total, "%d", hit->total);
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"save\":\"%s\",\"total\":%s,"
             "\"dc\":%d,\"saved\":%s,\"restrained\":%s",
             fighter_id(frame->state, frame->encounter, frame->target), context->moment,
             context->spell->save == TD_STR ? "str" : "dex", total, context->area.dc,
             hit->saved ? "true" : "false",
             frame->restraint_active ? "true" : "false");
    return record_area(frame->state, frame->encounter, frame->dice, &context->area,
                       "restraint-save", detail, error);
}

static bool area_restraint_exposure(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                    int slot, const TdZoneRule *spell, int only_seat,
                                    const char *moment, TdError *error)
{
    TdRestraintExposureContext context = {.area = encounter->areas[slot], .spell = spell,
        .slot = slot, .only_seat = only_seat, .moment = moment};
    const TdRuleProgram *rule = td_rule_find(TD_RULE_AREA_RESTRAINT_SPELL, spell->slug);
    if (!rule) return td_fail(error, "The area restraint rule is unavailable.");
    TdAreaCast enclosing_cast = dice->area_cast;
    dice->area_cast = (TdAreaCast){.spell = spell->slug, .save_ability = spell->save == TD_STR ? "str" : "dex",
                                   .dc = context.area.dc, .level = context.area.level};
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice,
        .source = context.area.source, .target = -1, .level = context.area.level,
        .rule_context = &context, .area_rule = rule, .select_area_targets = select_area_restraint_targets,
        .roll_area_save = roll_area_restraint_save, .resolve_area_restraint = resolve_area_restraint};
    bool resolved = td_rule_execute(rule, &frame, error);
    dice->area_cast = enclosing_cast;
    return resolved;
}

static bool select_insect_plague_targets(TdRuleFrame *frame, TdError *error)
{
    const TdAreaTriggerContext *context = frame->rule_context;
    bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    area_tiles(frame->encounter, &context->area, cells);
    for (int seat = 0; seat < frame->encounter->count; ++seat) {
        const TdFighter *target = &frame->encounter->fighters[seat];
        if (context->only_seat >= 0 && seat != context->only_seat) continue;
        if (!can_hit(frame->state, frame->encounter, seat) || !cells[target->y - 1][target->x - 1]) continue;
        if (frame->area_target_count >= TD_FIGHTERS_MAX)
            return td_fail(error, "Insect Plague target selection exceeded the encounter limit.");
        size_t index = frame->area_target_count++;
        frame->area_targets[index] = seat;
        TdSpellSaveTarget *hit = &frame->dice->area_cast.hits[index];
        hit->target.kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(hit->target.id, sizeof hit->target.id, "%s", fighter_id(frame->state, frame->encounter, seat));
    }
    frame->dice->area_cast.hit_count = frame->area_target_count;
    return true;
}

static bool roll_insect_plague_save(TdRuleFrame *frame, TdError *error)
{
    const TdAreaTriggerContext *context = frame->rule_context;
    TdSpellSaveTarget *hit = frame->spell_save;
    hit->rolled = true;
    TdEdge edge = context->spell->save == TD_DEX
        && td_combat_heavy_load(frame->state, frame->encounter, frame->target)
        ? TD_DISADVANTAGE : td_condition_save_edge(frame->encounter, frame->target, context->spell->save);
    return td_combat_save(frame->state, frame->encounter, frame->target, frame->dice,
        td_fighter_save_modifier(frame->state, frame->encounter, frame->target, context->spell->save),
        context->area.dc, edge, &hit->total, &hit->saved, error);
}

static bool resolve_insect_plague_damage(TdRuleFrame *frame, TdError *error)
{
    const TdAreaTriggerContext *context = frame->rule_context;
    TdSpellSaveTarget *hit = frame->spell_save;
    if (!apply_trigger_damage(frame, &context->area, context->spell, error)) return false;
    char detail[288];
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"save\":\"con\",\"total\":%d,\"dc\":%d,"
             "\"saved\":%s,\"rolled_damage\":%d,\"damage\":%d,\"damage_type\":\"%s\"",
             fighter_id(frame->state, frame->encounter, frame->target), context->moment, hit->total, context->area.dc,
             hit->saved ? "true" : "false", hit->pool, hit->damage, context->spell->damage_name);
    return record_area(frame->state, frame->encounter, frame->dice, &context->area, "damage", detail, error);
}

static bool insect_plague_exposure(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                   int slot, const TdZoneRule *spell, int only_seat,
                                   const char *moment, TdError *error)
{
    TdAreaTriggerContext context = {.area = encounter->areas[slot], .spell = spell,
                                    .only_seat = only_seat, .moment = moment};
    TdRuleProgram pinned_rule;
    if (!restore_trigger_rule(&context.area, spell, &pinned_rule, error)) return false;
    TdAreaCast enclosing_cast = dice->area_cast;
    dice->area_cast = (TdAreaCast){.spell = spell->slug, .damage_type = spell->damage_name,
        .second_type = pinned_rule.second_pool.count ? pinned_rule.second_damage_name : NULL,
        .save_ability = "con", .dc = context.area.dc, .level = context.area.level};
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = context.area.source,
        .target = -1, .level = context.area.level, .rule_context = &context, .area_rule = &pinned_rule,
        .area.origin = context.area.origin, .select_area_targets = select_insect_plague_targets,
        .roll_area_save = roll_insect_plague_save, .resolve_area_damage = resolve_insect_plague_damage};
    bind_trigger_pools(&frame, spell);
    bool resolved = td_rule_execute(&pinned_rule, &frame, error);
    dice->area_cast = enclosing_cast;
    return resolved;
}

static bool damage_without_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                const TdAreaEffect *area, const TdZoneRule *rule, int seat,
                                const char *moment, TdError *error)
{
    int pool = roll_area_damage(rule, area, dice, error);
    if (pool < 0) return false;
    int damage = apply_area_damage(state, encounter, dice, area, rule, seat, pool, error);
    if (damage < 0) return false;
    const TdFighter *target = &encounter->fighters[seat];
    char detail[224];
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"%s\",\"square\":[%d,%d],\"rolled_damage\":%d,"
             "\"damage\":%d,\"damage_type\":\"%s\"",
             seat ? target->npc.id : state->actor.id, moment, target->x, target->y, pool, damage, rule->damage_name);
    return record_area(state, encounter, dice, area, "damage", detail, error);
}

static bool caltrops_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                          const TdAreaEffect *area, const TdZoneRule *rule, int seat, bool *halted,
                          TdError *error)
{
    TdFighter *target = &encounter->fighters[seat];
    bool rolled = (seat || state->hp) && !td_incapacitated(encounter, seat);
    TdEdge edge = td_combat_heavy_load(state, encounter, seat) ? TD_DISADVANTAGE : td_condition_save_edge(encounter, seat, TD_DEX);
    int total = 0, damage = 0;
    bool saved = false;
    if (rolled && !td_combat_save(state, encounter, seat, dice,
        td_fighter_save_modifier(state, encounter, seat, TD_DEX),
        area->dc, edge, &total, &saved, error)) return false;
    if (!saved) {
        bool was_formed = target->form.kind != TD_FORM_NONE;
        damage = apply_area_damage(state, encounter, dice, area, rule, seat, 1, error);
        if (damage < 0) return false;
        if (target->form.kind) target->form.caltrops_wound = true;
        else if (!was_formed) {
            if (seat) target->npc.caltrops_wound = true;
            else state->caltrops_wound = encounter->player_caltrops_wound = true;
        }
        if (seat == encounter->turn) target->movement_halted = true;
        *halted = true;
    }
    char detail[256], face[24] = "null";
    if (rolled) snprintf(face, sizeof face, "%d", total);
    snprintf(detail, sizeof detail,
             ",\"target\":\"%s\",\"trigger\":\"entry\",\"dex_total\":%s,\"dc\":%d,\"saved\":%s,"
             "\"damage\":%d,\"damage_type\":\"piercing\",\"movement_halted\":%s,\"caltrops_wound\":%s",
             seat ? target->npc.id : state->actor.id, face, area->dc, saved ? "true" : "false", damage,
             saved ? "false" : "true",
             td_combat_caltrops_wound(encounter, seat) ? "true" : "false");
    return record_area(state, encounter, dice, area, "hazard-save", detail, error);
}

static bool area_hit_on_placement(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                  int slot, TdError *error)
{
    TdAreaEffect cloud = encounter->areas[slot];
    const TdZoneRule *spell = rule_for(cloud.kind);
    if (!spell || !(spell->triggers & ON_CAST)) return true;
    if (cloud.kind == TD_BLACK_TENTACLES)
        return black_tentacles_exposure(state, encounter, dice, slot, spell, -1, "cast", false, error);
    if (cloud.kind == TD_INSECT_PLAGUE)
        return insect_plague_exposure(state, encounter, dice, slot, spell, -1, "cast", error);
    if (cloud.kind == TD_ENTANGLE)
        return area_restraint_exposure(state, encounter, dice, slot, spell, -1, "cast", error);
    bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    area_tiles(encounter, &cloud, cells);
    int pool = -1;
    for (int seat = 0; seat < encounter->count; ++seat) {
        const TdFighter *target = &encounter->fighters[seat];
        if (!can_hit(state, encounter, seat) || !cells[target->y - 1][target->x - 1]) continue;
        if (spell->restrains) {
            if (!restrain_save(state, encounter, dice, &encounter->areas[slot], spell, seat, "cast", error)) return false;
            continue;
        }
        if (spell->knocks_prone) {
            if (!prone_save(state, encounter, dice, &cloud, seat, "cast", error)) return false;
            continue;
        }
        if (pool < 0) pool = roll_area_damage(spell, &cloud, dice, error);
        if (pool < 0 || !damage_on_save(state, encounter, dice, &cloud, spell, seat, pool,
                                           "cast", true, error)) return false;
    }
    return true;
}

static int drift(int origin, int caster, int distance, int limit)
{
    int moved = origin + distance * ((origin > caster) - (origin < caster));
    return moved < 1 ? 1 : moved > limit ? limit : moved;
}

bool td_areas_begin_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    for (int slot = 0; slot < TD_AREA_LIMIT; ++slot) encounter->areas[slot].entries = 0;
    int source = encounter->turn;
    TdAreaEffect *cloud = &encounter->areas[source];
    const TdZoneRule *spell = rule_for(cloud->kind);
    if (!spell || !spell->drift_steps) return true;
    const TdFighter *caster = &encounter->fighters[source];
    int x = cloud->x, y = cloud->y;
    /* OGM chooses east when the cloud is centered on its caster. */
    int away_x = (x == caster->x && y == caster->y) ? caster->x - 1 : caster->x;
    cloud->x = drift(x, away_x, spell->drift_steps, TD_BOARD_WIDTH);
    cloud->y = drift(y, caster->y, spell->drift_steps, TD_BOARD_HEIGHT);
    if (x == cloud->x && y == cloud->y) return true;
    refresh_area_terrain(encounter);
    char detail[48];
    snprintf(detail, sizeof detail, ",\"from\":[%d,%d]", x, y);
    return record_area(state, encounter, dice, cloud, "drifted", detail, error)
        && td_areas_disperse(state, encounter, dice, error);
}

static bool trigger_at(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat,
                       unsigned trigger, TdSquare from, bool careful, bool *halted, TdError *error)
{
    const TdFighter *target = &encounter->fighters[seat];
    for (int slot = 0; slot < TD_AREA_LIMIT; ++slot) {
        if (!can_hit(state, encounter, seat)) break;
        TdAreaEffect *cloud = &encounter->areas[slot];
        const TdZoneRule *spell = rule_for(cloud->kind);
        if (!spell || !(spell->triggers & trigger)) continue;
        bool landing = target->flying && target->landing && spell->ground_only;
        if (target->flying && spell->ground_only && !landing) continue;
        unsigned bit = 1u << seat;
        if (trigger == AT_START && spell->damages_held_at_start && (cloud->entries & bit)) continue;
        if (spell->restrains && (cloud->held & bit)) {
            if (trigger == AT_START && spell->damages_held_at_start) {
                if (cloud->kind == TD_BLACK_TENTACLES) {
                    if (!black_tentacles_exposure(state, encounter, dice, slot, spell, seat,
                                                  "turn-start", true, error)) return false;
                } else {
                    TdAreaEffect snapshot = *cloud;
                    if (!damage_without_save(state, encounter, dice, &snapshot, spell, seat,
                                             "turn-start", error)) return false;
                }
            }
            continue;
        }
        bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        bool heat[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        if (trigger == AT_END && spell->hot_depth) wall_tiles(encounter, cloud, spell, cells, heat);
        else area_tiles(encounter, cloud, cells);
        if (!cells[target->y - 1][target->x - 1] && !heat[target->y - 1][target->x - 1]) continue;
        if (trigger == EACH_STEP) {
            TdAreaEffect snapshot = *cloud;
            if (!damage_without_save(state, encounter, dice, &snapshot, spell, seat, "step", error)) return false;
            continue;
        }
        if (cloud->kind == TD_BURNING_WEB_AREA) {
            if (cloud->held & bit) continue;
            cloud->held |= bit;
            TdAreaEffect snapshot = *cloud;
            if (!damage_without_save(state, encounter, dice, &snapshot, spell, seat, "turn-start", error)) return false;
            continue;
        }
        if (trigger == ON_ENTRY) {
            if ((cloud->entries & bit) || (!landing && cells[from.y - 1][from.x - 1])) continue;
            if (careful && spell->careful_skips) {
                char detail[96];
                snprintf(detail, sizeof detail, ",\"target\":\"%s\"",
                         seat ? target->npc.id : state->actor.id);
                if (!record_area(state, encounter, dice, cloud, "crossed-carefully", detail, error)) return false;
                continue;
            }
            cloud->entries |= bit;
        }
        if (spell->wounds_on_failure) {
            if (!caltrops_save(state, encounter, dice, cloud, spell, seat, halted, error)) return false;
            continue;
        }
        const char *moment = trigger == AT_START ? "turn-start" : trigger == AT_END ? "turn-end" : "entry";
        if (cloud->kind == TD_WALL_OF_FIRE) {
            TdAreaEffect snapshot = *cloud;
            if (!damage_without_save(state, encounter, dice, &snapshot, spell, seat, moment, error)) return false;
            continue;
        }
        if (spell->restrains) {
            if (cloud->kind == TD_BLACK_TENTACLES) {
                if (!black_tentacles_exposure(state, encounter, dice, slot, spell, seat, moment, false, error))
                    return false;
            } else if (cloud->kind == TD_WEB) {
                if (!area_restraint_exposure(state, encounter, dice, slot, spell, seat, moment, error)) return false;
            } else if (!restrain_save(state, encounter, dice, cloud, spell, seat, moment, error)) return false;
            continue;
        }
        if (spell->knocks_prone) {
            if (!prone_save(state, encounter, dice, cloud, seat, moment, error)) return false;
            continue;
        }
        if (cloud->kind == TD_INSECT_PLAGUE) {
            if (!insect_plague_exposure(state, encounter, dice, slot, spell, seat, moment, error)) return false;
            continue;
        }
        if (!spell->damage_dice) {
            if (!stinking_cloud_save(state, encounter, dice, slot, seat, error)) return false;
            continue;
        }
        TdAreaEffect snapshot = *cloud;
        if (!damage_on_save(state, encounter, dice, &snapshot, spell, seat, -1, moment, false, error))
            return false;
    }
    return true;
}

bool td_areas_start_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    return trigger_at(state, encounter, dice, encounter->turn, AT_START, (TdSquare){0}, false, NULL, error);
}

bool td_areas_end_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    return trigger_at(state, encounter, dice, encounter->turn, AT_END, (TdSquare){0}, false, NULL, error);
}

bool td_areas_after_arrival(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat,
                         TdSquare from, TdArrival arrival, bool *halted, TdError *error)
{
    const TdFighter *target = &encounter->fighters[seat];
    unsigned bit = 1u << seat;
    for (int source = 0; source < encounter->count; ++source) {
        TdAreaEffect *area = &encounter->areas[source];
        if (area->kind != TD_WEB || !(area->held & bit)) continue;
        bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
        area_tiles(encounter, area, cells);
        if (cells[target->y - 1][target->x - 1]) continue;
        char detail[96];
        snprintf(detail, sizeof detail, ",\"target\":\"%s\"", fighter_id(state, encounter, seat));
        if (!release_area_holds(state, encounter, dice, area, bit, "left-web", detail, error)) return false;
    }
    bool careful = arrival == TD_ARRIVE_CAREFUL;
    return (arrival == TD_ARRIVE_TELEPORT || trigger_at(state, encounter, dice, seat, EACH_STEP, from, careful, halted, error))
        && trigger_at(state, encounter, dice, seat, ON_ENTRY, from, careful, halted, error);
}
