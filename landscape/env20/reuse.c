/* ENV20. One equipment carry from west and a return along the walked path.
 * Four compass slots per station. Zero seconds means no physical opening.
 * The frozen graph names west 0, east 1 and interior stations 2..23. */
#include <stdint.h>
#include <string.h>

enum { N = 24, WEST = 0, EAST = 1 };
enum { FACE, EXIT, BLOCK, TIME, EXHAUSTED };
typedef struct { uint8_t to, seconds, step; } Leg;
typedef struct { Leg legs[N][4]; } Mine;
typedef struct {
    uint16_t seconds;
    uint8_t reason, count, path[N];
} Trip;

/* The validated adapter supplies a simple reported route excluding west.
 * Once that route ends, only local openings and the costs of one step are visible. */
int carry(const Mine *mine, const uint8_t *guide, unsigned length,
          unsigned blocked, unsigned budget, Trip *out)
{
    if (length >= N || blocked > N || budget > UINT16_MAX) return 0;
    Trip trip = {0};
    uint32_t seen = 1u << WEST;
    unsigned p = WEST;
    for (;;) {
        const Leg *choice = NULL;
        unsigned degree = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const Leg *leg = &mine->legs[p][i];
            if (!leg->seconds) continue;
            ++degree;
            if (leg->to >= N || leg->step >= N) return 0;
            if (seen & (1u << leg->to)) continue;
            if (trip.count < length && leg->to != guide[trip.count]) continue;
            if (!choice) choice = leg;
        }
        if (p == EAST) { trip.reason = EXIT; break; }
        if (p != WEST && degree == 1) { trip.reason = FACE; break; }
        if (!choice) { trip.reason = EXHAUSTED; break; }
        if (choice->step == blocked) { trip.reason = BLOCK; break; }
        unsigned reverse = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const Leg *back = &mine->legs[choice->to][i];
            if (back->to == p && back->step == choice->step) reverse += back->seconds;
        }
        if (!reverse) return 0;
        unsigned total = trip.seconds + choice->seconds + reverse;
        if (total > budget) { trip.reason = TIME; break; }
        trip.seconds = (uint16_t)total;
        p = choice->to;
        seen |= 1u << p;
        trip.path[trip.count++] = (uint8_t)p;
    }
    *out = trip;
    return 1;
}
