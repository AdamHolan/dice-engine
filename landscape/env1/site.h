#ifndef TREEDALE_ENV1_SITE_H
#define TREEDALE_ENV1_SITE_H

#include "../terrain.h"

enum {
    ENV1_CLAY_STEP=40,
    ENV1_CLAY_COLS=(C2_COLS-1)*C2_STEP/ENV1_CLAY_STEP+1,
    ENV1_CLAY_ROWS=(C2_ROWS-1)*C2_STEP/ENV1_CLAY_STEP+1,
    ENV1_CLAY_COUNT=ENV1_CLAY_COLS*ENV1_CLAY_ROWS,
    ENV1_SPAN=16, ENV1_MARGIN=5, ENV1_PROFILE=ENV1_SPAN+2*ENV1_MARGIN+1,
    ENV1_CLAY_HALF_CM=150, ENV1_HEIGHT_CM=200, ENV1_WIDTH_CM=130,
    ENV1_DIG_M=110, ENV1_GRADE_PER_MILLE=60
};

// Read-only once returned. Zero west means no qualifying ridge. Otherwise the
// profile starts at west-ENV1_MARGIN and the east mouth is west+ENV1_SPAN.
// The original aligned site alone owns these fields. No graph or history here.
typedef struct {
    uint32_t seed;
    int32_t bed_cm[C2_COUNT];
    uint8_t water[C2_COUNT], travel[C2_COUNT];
    uint16_t west;
    uint8_t richness[ENV1_CLAY_COUNT];
    uint8_t terrain_digest[32], digest[32];
} Env1Site;

typedef enum {
    ENV1_OK, ENV1_INVALID, ENV1_MEMORY, ENV1_TERRAIN, ENV1_IDENTITY
} Env1Status;

// The caller owns the returned site and releases it with free(). On failure
// *out is unchanged. A rejected site is a successful, identified result.
Env1Status env1_make_site(uint64_t seed, Env1Site **out);
uint16_t env1_ridge(const C2Site cells[static C2_COUNT]);
// Version 1 synthetic layer, with no terrain or excavation draws.
int env1_fill_clay(uint32_t seed, uint8_t richness[static ENV1_CLAY_COUNT]);
int32_t env1_clay_centre(const Env1Site *site);  // requires a qualifying ridge

// Canonical v1 JSON, no newline. Stop on the first sink failure (zero).
typedef int (*Env1Sink)(void *ctx, const char *data, size_t size);
int env1_write_site(const Env1Site *site, Env1Sink sink, void *ctx);

#endif
