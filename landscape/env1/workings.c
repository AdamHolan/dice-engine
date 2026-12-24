/* One clay face. No opposite portal, other crew, seed or travel data.
 * Stations are cardinal neighbours on the bed grid. Thus profiles are linear
 * between samples, and any intersection of two drives is a grid vertex. */
#include <math.h>

typedef struct {
    int x, y, z;             /* east/south m, floor cm */
    int roof, length;        /* ground above ceiling cm, charged segment cm */
    int yield, score;        /* midpoint clay index, net after turning */
} Station;

typedef struct {
    int cols, rows, step, clay_cols, clay_rows, clay_step;
    int bottom, top, budget_m, grade, height, min_cover;
} Site;

enum { INVALID = -1, BUDGET, NO_FACE, GRADE, COVER, CLAY, TURN };
#ifndef ENV1_TURN_COST
#define ENV1_TURN_COST 2000
#endif
enum { CUT_M = 30, TURN_COST = ENV1_TURN_COST };

static double richness(const Site *s, const int *grid, double x, double y)
{
    double u = x / s->clay_step, v = y / s->clay_step;
    int i = (int)u, j = (int)v, w = s->clay_cols;
    if (i == w - 1) --i;
    if (j == s->clay_rows - 1) --j;
    u -= i;
    v -= j;
    const int *p = grid + j*w + i;
    return (1-v)*((1-u)*p[0] + u*p[1]) + v*((1-u)*p[w] + u*p[w+1]);
}

static int visited(const Station *path, int count, int x, int y)
{
    for (int i = 0; i < count; ++i)
        if (path[i].x == x && path[i].y == y) return 1;
    return 0;
}

/* The wrapper supplies validated grid sizes and path[0] at the mouth.
 * Aim to centre the gallery vertically in the seam, limited by grade.
 * A full station costs its slant length rounded UP to whole cm. */
int env1_dig(const Site *s, const int *bed, const int *clay,
             Station *path, int capacity, int *count)
{
    static const int dir[][2] = {{1,0}, {0,1}, {-1,0}, {0,-1}};
    int step = s->step, budget = s->budget_m * 100;
    int target = s->bottom + (s->top - s->bottom - s->height) / 2;
    int rise = s->grade * step / 10;
    int heading = -1;
    *count = 1;
    path[0].roof = -s->height;

    for (;;) {
        Station p = path[*count-1], best = {0};
        int dz = target - p.z;
        if (dz > rise) dz = rise;
        if (dz < -rise) dz = -rise;
        int cost = (int)ceil(hypot(step * 100, dz));
        if (cost > budget) return BUDGET;
        if (*count >= capacity) return INVALID;
        int face = -1, reason = NO_FACE;
        int ground = bed[p.y/step * s->cols + p.x/step];
        for (int d = 0; d < 4; ++d) {
            Station q = {p.x + dir[d][0]*step, p.y + dir[d][1]*step,
                         p.z + dz, 0, cost, 0, 0};
            if (q.x < 0 || q.y < 0 || q.x/step >= s->cols || q.y/step >= s->rows ||
                visited(path, *count, q.x, q.y)) continue;
            int next = bed[q.y/step * s->cols + q.x/step];
            if (reason < GRADE) reason = GRADE;
            if (next <= q.z) continue;  /* no suspended floors */
            q.roof = next - q.z - s->height;
            if (reason < COVER) reason = COVER;
            /* Only the initial approach may be an open or shallow cut.
             * By 30 m and at every later station we require 50 cm of rock. */
            if (q.roof < s->min_cover &&
                (p.roof >= s->min_cover || *count * step >= CUT_M)) continue;
            if (reason < CLAY) reason = CLAY;
            double floor_z = (p.z + q.z) * 0.5;
            double top = fmin(s->top, fmin(floor_z + s->height, (ground + next)*0.5));
            double thickness = top - fmax(s->bottom, floor_z);
            if (thickness <= 0) continue;
            double quality = richness(s, clay, (p.x+q.x)*0.5, (p.y+q.y)*0.5);
            q.yield = (int)floor(quality * thickness);
            if (!q.yield) continue;
            if (reason < TURN) reason = TURN;
            q.score = q.yield - ((heading >= 0 && heading != d) ? TURN_COST : 0);
            /* Same effort for each advance. Break equal net yield by cover,
             * then fixed direction order east, south, west, north. */
            if (q.score > 0 && (q.score > best.score ||
                (q.score == best.score && q.roof > best.roof))) {
                best = q;
                face = d;
            }
        }
        if (face < 0) return reason;
        path[(*count)++] = best;
        budget -= cost;
        heading = face;
    }
}
