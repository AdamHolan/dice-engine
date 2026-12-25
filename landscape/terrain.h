#ifndef TREEDALE_C2_TERRAIN_H
#define TREEDALE_C2_TERRAIN_H

#include <stddef.h>
#include <stdint.h>

#define C2_VERSION "C2.1"
enum { C2_COLS=161, C2_ROWS=129, C2_COUNT=C2_COLS*C2_ROWS, C2_STEP=10 };
typedef struct {
    int32_t bed, surface;                 // centimetres
    uint16_t downstream, area, distance;  // index, contributing samples, metres
    uint8_t water, ford, slope, flood, soil, woods, stone, sun, travel,
            home, field, access, mill, grove, lookout, shade;
} C2Site;
_Static_assert(sizeof(C2Site)==32 && offsetof(C2Site,water)==14, "unexpected site layout");

// Caller supplies exactly C2_COUNT records. Returns one on success.
int landscape(uint32_t seed, C2Site *s, size_t bytes);

#endif
