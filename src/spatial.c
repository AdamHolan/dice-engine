/* Grid corner tracing adapted from Open Game Master, src/lib/battlemap/sight-lines.ts.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <stdlib.h>
#include <string.h>

typedef struct { int x, y; } Square;

typedef struct {
    const TdEncounter *encounter;
    Square source, target;
    int minimum;
    int screen;
} Trace;

static bool same(Square a, Square b) { return a.x == b.x && a.y == b.y; }

static bool blocks(const Trace *trace, int x, int y)
{
    Square square = {x, y};
    if (same(square, trace->source) || same(square, trace->target)) return false;
    if (trace->screen >= 0) {
        const TdFighter *fighter = &trace->encounter->fighters[trace->screen];
        return fighter->x == x && fighter->y == y;
    }
    return x >= 1 && y >= 1 && x <= TD_BOARD_WIDTH && y <= TD_BOARD_HEIGHT
        && trace->encounter->terrain[y - 1][x - 1] >= trace->minimum;
}

static int gcd(int a, int b)
{
    while (b) {
        int remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

static bool edge_clear(Square a, Square b, const Trace *trace, bool grazing)
{
    bool horizontal = a.y == b.y;
    int from = horizontal ? a.x : a.y;
    int to = horizontal ? b.x : b.y;
    int start = from < to ? from : to, end = from < to ? to : from;
    bool previous_before = false, previous_after = false;
    for (int i = start; i < end; ++i) {
        bool before = horizontal ? blocks(trace, i, a.y - 1) : blocks(trace, a.x - 1, i);
        bool after = horizontal ? blocks(trace, i, a.y) : blocks(trace, a.x, i);
        bool pinched = (previous_before || before) && (previous_after || after);
        if (grazing ? pinched : before || after) return false;
        previous_before = before;
        previous_after = after;
    }
    return true;
}

static bool line_clear(Square a, Square b, const Trace *trace, bool grazing)
{
    if (same(a, b)) return true;
    if (a.x == b.x || a.y == b.y) return edge_clear(a, b, trace, grazing);
    if (a.x > b.x) {
        Square swap = a;
        a = b;
        b = swap;
    }
    int dx = b.x - a.x, dy = b.y - a.y;
    for (int col = a.x; col < b.x; ++col) {
        int start = a.y * dx + dy * (col - a.x), end = start + dy;
        int low = start < end ? start : end, high = start < end ? end : start;
        for (int row = low / dx; row <= (high - 1) / dx; ++row) {
            if (blocks(trace, col, row)) return false;
        }
    }
    int segments = gcd(dx, abs(dy));
    for (int i = 1; i < segments; ++i) {
        int x = a.x + i * dx / segments, y = a.y + i * dy / segments;
        bool pinched = dy > 0 ? blocks(trace, x, y - 1) && blocks(trace, x - 1, y)
            : blocks(trace, x - 1, y - 1) && blocks(trace, x, y);
        if (pinched) return false;
    }
    return true;
}

static int corners(Square square, const Trace *trace, Square result[4])
{
    int count = 0;
    for (int y = 0; y <= 1; ++y) {
        for (int x = 0; x <= 1; ++x) {
            if (!blocks(trace, square.x + (x ? 1 : -1), square.y)
                || !blocks(trace, square.x, square.y + (y ? 1 : -1))) {
                result[count++] = (Square){square.x + x, square.y + y};
            }
        }
    }
    return count;
}

bool td_board_line_of_effect(const TdEncounter *encounter, int ax, int ay, int bx, int by)
{
    if (ax == bx && ay == by) return true;
    Trace trace = {.encounter = encounter, .source = {ax, ay}, .target = {bx, by},
                   .minimum = TD_WALL, .screen = -1};
    Square starts[4], ends[4];
    int a = corners(trace.source, &trace, starts), b = corners(trace.target, &trace, ends);
    for (int i = 0; i < a; ++i) {
        for (int j = 0; j < b; ++j) {
            if (line_clear(starts[i], ends[j], &trace, false)) return true;
        }
    }
    return false;
}

bool td_target_geometry_check(const TdEncounter *encounter, TdSquare origin, TdSquare point, int range_cells,
                           bool require_open_square, TdTargetGeometryCheck *check, TdError *error)
{
    if (!encounter || !check || range_cells < 0)
        return td_fail(error, "A point-target query needs a current encounter and nonnegative range.");
    memset(check, 0, sizeof *check);
    if (origin.x < 1 || origin.x > TD_BOARD_WIDTH || origin.y < 1 || origin.y > TD_BOARD_HEIGHT)
        return td_fail(error, "A target geometry query needs an on-board origin.");
    bool on_board = point.x >= 1 && point.x <= TD_BOARD_WIDTH
        && point.y >= 1 && point.y <= TD_BOARD_HEIGHT;
    if (!on_board) {
        check->rejection = TD_TARGET_REJECT_NOT_TARGETABLE;
        return true;
    }
    check->open_square = on_board && encounter->terrain[point.y - 1][point.x - 1] == TD_OPEN;
    check->distance_cells = td_board_distance(origin.x, origin.y, point.x, point.y);
    check->within_range = check->distance_cells <= range_cells;
    check->line_of_effect = td_board_line_of_effect(encounter, origin.x, origin.y, point.x, point.y);
    if (require_open_square && !check->open_square) check->rejection = TD_TARGET_REJECT_NOT_TARGETABLE;
    else if (!check->within_range) check->rejection = TD_TARGET_REJECT_OUT_OF_RANGE;
    else if (!check->line_of_effect) check->rejection = TD_TARGET_REJECT_NO_LINE_OF_EFFECT;
    check->eligible = check->rejection == TD_TARGET_REJECT_NONE;
    return true;
}

bool td_target_consent_check(sqlite3 *db, TdActorRef target, const char *scope,
                             bool encounter_active, bool require_willing_outside_encounter,
                             TdConsentFacts *facts, TdTargetRejection *rejection, TdError *error)
{
    if (!facts || !rejection || !scope || !scope[0]
        || (target.kind != TD_PLAYER_ACTOR && target.kind != TD_NPC_ACTOR))
        return td_fail(error, "A target consent check needs a typed actor, scope and output values.");
    *facts = (TdConsentFacts){.willing = true};
    *rejection = TD_TARGET_REJECT_NONE;
    if (target.kind == TD_NPC_ACTOR) {
        if (!td_npc_consent_query(db, target, scope, facts, error)) return false;
    }
    if (require_willing_outside_encounter && !encounter_active && !facts->willing) {
        *rejection = TD_TARGET_REJECT_UNWILLING;
        TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = target};
        td_error_set_target_candidate(error, &ref, *rejection);
    }
    return true;
}

static bool center_ray_has(const bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH],
                           int x, int y, int bx, int by, bool include_endpoints)
{
    int dx = abs(bx - x), dy = -abs(by - y);
    int sx = x < bx ? 1 : -1, sy = y < by ? 1 : -1;
    int error = dx + dy;
    bool first = true;
    for (;;) {
        bool last = x == bx && y == by;
        if ((include_endpoints || (!first && !last)) && cells[y - 1][x - 1]) return true;
        if (last) return false;
        first = false;
        int doubled = 2 * error;
        if (doubled >= dy) {
            error += dy;
            x += sx;
        }
        if (doubled <= dx) {
            error += dx;
            y += sy;
        }
    }
}

TdVision td_vision(const TdPlayState *state, const TdNpc *npc)
{
    if (!state) return (TdVision){0};
    if (!npc) return (TdVision){.darkvision_cells = td_darkvision_feet(&state->actor) / 5};
    if (npc->familiar_walk && state->profile) return state->profile->familiar_vision;
    return (TdVision){0};
}

bool td_vision_in_dark(TdVision vision, bool magical, int distance_cells)
{
    return distance_cells >= 0 && vision.darkvision_cells > 0 && distance_cells <= vision.darkvision_cells
        && (!magical || vision.devils_sight);
}

bool td_board_sight(const TdEncounter *encounter, int seat, int bx, int by)
{
    if (seat < 0 || seat >= encounter->count) return false;
    const TdFighter *eye = &encounter->fighters[seat];
    int ax = eye->x, ay = eye->y;
    TdVision vision = td_vision(encounter->player_state, seat ? &eye->npc : NULL);
    bool darkvision = !eye->form.kind && td_vision_in_dark(vision, encounter->magical_darkness,
                                                         td_board_distance(ax, ay, bx, by));
    return (ax == bx && ay == by) || ((!encounter->scene_dark || darkvision) && td_board_line_of_effect(encounter, ax, ay, bx, by)
        && !center_ray_has(encounter->obscured, ax, ay, bx, by, true));
}

static int blocked_rays(const Trace *trace)
{
    Square starts[4], ends[4];
    int a = corners(trace->source, trace, starts), b = corners(trace->target, trace, ends);
    int best = 4;
    for (int i = 0; i < a && best > 0; ++i) {
        int blocked = 4 - b;
        for (int j = 0; j < b && blocked < best; ++j) {
            if (!line_clear(starts[i], ends[j], trace, true)) ++blocked;
        }
        if (blocked < best) best = blocked;
    }
    return best;
}

static int cover_between(const TdEncounter *encounter, Square from, Square to, int source, int target)
{
    if (center_ray_has(encounter->spell_cover, from.x, from.y, to.x, to.y, false)) return 5;
    Trace trace = {.encounter = encounter, .source = from, .target = to,
                   .minimum = TD_COVER, .screen = -1};
    int blocked = blocked_rays(&trace);
    if (blocked) return blocked >= 3 ? 5 : 2;
    if (td_board_distance(from.x, from.y, to.x, to.y) > 1) {
        for (int i = 0; i < encounter->count; ++i) {
            if (i != source && i != target && encounter->fighters[i].active) {
                trace.screen = i;
                if (blocked_rays(&trace)) return 2;
            }
        }
    }
    return 0;
}

int td_board_cover(const TdEncounter *encounter, int source, int target)
{
    const TdFighter *from = &encounter->fighters[source];
    const TdFighter *to = &encounter->fighters[target];
    return cover_between(encounter, (Square){from->x, from->y}, (Square){to->x, to->y}, source, target);
}

int td_board_cover_from_point(const TdEncounter *encounter, int x, int y, int target)
{
    const TdFighter *to = &encounter->fighters[target];
    return cover_between(encounter, (Square){x, y}, (Square){to->x, to->y}, -1, target);
}

int td_board_cover_at(const TdEncounter *encounter, int source, TdSquare target)
{
    const TdFighter *from = &encounter->fighters[source];
    return cover_between(encounter, (Square){from->x, from->y}, (Square){target.x, target.y}, source, -1);
}
