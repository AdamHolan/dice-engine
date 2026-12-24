// ENV1 surface alignment on the 10 m C2.1 grid. No underground inputs.
#include <stdint.h>
#include <stdlib.h>

enum { N = 161 * 129, FOOT = 0, CART = 1, DRY_ONLY = 2 };
#include "../walk_heap.h"

// Centiseconds. Level pace is 1.25 m/s on foot or 1 m/s with a loaded cart.
// Mean resistance scales level time by 1 to 2. Elevation adds seconds per
// vertical metre, with a smaller braking penalty on descents.
static int elapsed(int mode, int run_cm, int resistance_sum, int rise_cm)
{
    int pace = mode == CART ? 5 : 4;
    int level = (run_cm * pace * (200 + resistance_sum) + 999) / 1000;
    int uphill = mode == CART ? 10 : 6;
    int downhill = mode == CART ? 4 : 2;
    return level + (rise_cm > 0 ? rise_cm * uphill : -rise_cm * downhill);
}

typedef struct {
    int cols, rows;
    const int32_t *bed;
    const uint8_t *resistance, *blocked;
} Grid;

// Minimize total out-and-back time along one shared alignment. The heap
// breaks ties by row-major index. Equal offers retain the first predecessor.
// Even a simple path through N points costs under INT32_MAX centiseconds.
static int search(const Grid *g, int a, int b, int mode, int *previous)
{
    count = reached = 0;
    int w = g->cols;
    for (int i = 0; i < w * g->rows; ++i) cost[i] = INT32_MAX;
    relax(a, 0);
    while (count) {
        int i = pop();
        if (i == b) return 1;
        int x = i % w, y = i / w;
        for (int dy = -1; dy <= 1; ++dy) {
            if (y + dy < 0 || y + dy >= g->rows) continue;
            for (int dx = -1; dx <= 1; ++dx) {
                if ((!dx && !dy) || x + dx < 0 || x + dx >= w) continue;
                int j = i + dy * w + dx;
                if (g->blocked[j]) continue;
                if (dx && dy && (g->blocked[i + dx] || g->blocked[i + dy*w])) continue;
                int run = dx && dy ? 1414 : 1000;
                int step = run;
                if (mode != DRY_ONLY) {
                    int64_t dz = (int64_t)g->bed[j] - g->bed[i];
                    int grade = mode == CART ? 12 : 35;
                    if (llabs(dz) * 100 > run * grade) continue;
                    int r = g->resistance[i] + g->resistance[j];
                    step = elapsed(mode, run, r, (int)dz) + elapsed(mode, run, r, (int)-dz);
                }
                if (cost[i] + step < cost[j]) {
                    previous[j] = i;
                    relax(j, cost[i] + step);
                }
            }
        }
    }
    return 0;
}

// Output indices run a to b. Times are [foot out, foot back, cart out,
// cart back] in centiseconds. The caller serializes unavailable cart times
// as null. The shared walk_heap workspace requires serialized calls.
int env1_surface(int cols, int rows, const int32_t *bed, const uint8_t *resistance,
                 const uint8_t *blocked, int a, int b, int *path, int *times)
{
    if (cols < 1 || rows < 1 || cols > N / rows || a < 0 || b < 0 ||
        a >= cols * rows || b >= cols * rows || a == b) return -1;
    if (blocked[a] || blocked[b]) return 0;
    Grid grid = {cols, rows, bed, resistance, blocked};
    int previous[N];
    int mode = CART;
    if (!search(&grid, a, b, CART, previous)) {
        mode = FOOT;
        if (!search(&grid, a, b, FOOT, previous))
            return search(&grid, a, b, DRY_ONLY, previous) ? -2 : 0;
    }

    int n = 1;
    for (int i = b; i != a; i = previous[i]) ++n;
    path[0] = a;
    int j = b;
    for (int k = 0; k < 4; ++k) times[k] = 0;
    for (int k = n - 1; k > 0; --k) {
        path[k] = j;
        int i = previous[j];
        int run = i / cols != j / cols && i % cols != j % cols ? 1414 : 1000;
        int r = resistance[i] + resistance[j], dz = bed[j] - bed[i];
        for (int m = FOOT; m <= mode; ++m) {
            times[2*m] += elapsed(m, run, r, dz);
            times[2*m + 1] += elapsed(m, run, r, -dz);
        }
        j = i;
    }
    return n;
}
