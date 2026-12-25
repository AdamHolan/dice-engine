#ifndef TREEDALE_POPULATION_TRAITS_H
#define TREEDALE_POPULATION_TRAITS_H

#include <stdint.h>

/* Stable population streams shared by E6 and the gameplay importer. */
enum { TD_PATIENCE = 12, TD_SOCIABILITY = 1, TD_RISK_TOLERANCE = 13, TD_PRECISION = 14 };

static inline uint32_t td_population_draw(uint32_t seed, uint32_t id, uint32_t stream)
{
    uint32_t x = seed + id * 0x9e3779b9u + stream * 0x85ebca6bu;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

static inline unsigned td_population_trait(uint32_t seed, uint32_t resident, unsigned slot)
{
    return td_population_draw(seed, resident, 10 + slot) & 15u;
}

#endif
