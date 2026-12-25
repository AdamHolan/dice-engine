// Frozen ENV1 v1 site generation. Keep the compact fields for native users.
// Stream the original ordered JSON only at the identifier and export boundaries.
#include "site.h"
#include "digest.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(C2_COUNT <= UINT16_MAX, "west index no longer fits");

uint16_t env1_ridge(const C2Site cells[static C2_COUNT])
{
    int64_t best = -1;
    unsigned chosen = 0;
    for (unsigned y=8; y<C2_ROWS-8; ++y) {
        for (unsigned x=2*ENV1_MARGIN; x<C2_COLS-ENV1_SPAN-2*ENV1_MARGIN; ++x) {
            unsigned i=y*C2_COLS+x, j=i+ENV1_SPAN;
            const C2Site *yard=&cells[i-ENV1_MARGIN], *pit=&cells[j+ENV1_MARGIN];
            if (yard->water || pit->water) continue;
            int64_t a=cells[i].bed, b=cells[j].bed;
            if (a-b > 300 || b-a > 300 || cells[i+1].bed <= a || cells[j-1].bed <= b)
                continue;
            int64_t rise = cells[i+ENV1_SPAN/2].bed - (a > b ? a : b);
            int grade = yard->slope > pit->slope ? yard->slope : pit->slope;
            if (rise < 400 || grade > 18 || rise-20*grade <= best) continue;
            unsigned k=i;
            while (k<=j && !cells[k].water) ++k;
            if (k<=j) continue;
            best = rise-20*grade;
            chosen = i;  // strict improvement preserves the first row-major tie
        }
    }
    return (uint16_t)chosen;
}

int32_t env1_clay_centre(const Env1Site *s)
{
    int64_t sum = (int64_t)s->bed_cm[s->west] + s->bed_cm[s->west+ENV1_SPAN];
    return (int32_t)((sum - (sum < 0)) / 2);  // floor even below sea level
}

typedef struct {
    Env1Sink sink;
    void *ctx;
    size_t used;
    int failed;
    char bytes[4096];
} Writer;

static void flush(Writer *w)
{
    if (!w->failed && w->used && !w->sink(w->ctx, w->bytes, w->used)) w->failed=1;
    w->used=0;
}

static void append(Writer *w, const char *text, size_t len)
{
    // All fragments are fixed keys, hex digits or individual integers.
    if (len > sizeof w->bytes - w->used) flush(w);
    if (w->failed || len > sizeof w->bytes) { w->failed=1; return; }
    memcpy(w->bytes+w->used, text, len);
    w->used += len;
}

#define TEXT(w, literal) append((w), (literal), sizeof(literal)-1)

static void number(Writer *w, int64_t value)
{
    char digits[21];
    size_t i=sizeof digits;
    uint64_t n = value < 0 ? 0-(uint64_t)value : (uint64_t)value;
    do {
        digits[--i]=(char)('0'+n%10);
        n/=10;
    } while (n);
    if (value < 0) digits[--i]='-';
    append(w, digits+i, sizeof digits-i);
}

static void hex(Writer *w, const uint8_t digest[32])
{
    const char digits[]="0123456789abcdef";
    char text[64];
    for (unsigned i=0; i<32; ++i) {
        text[2*i]=digits[digest[i]>>4];
        text[2*i+1]=digits[digest[i]&15];
    }
    append(w, text, sizeof text);
}

static void ratings(Writer *w, const uint8_t *v, size_t n)
{
    TEXT(w,"[");
    for (size_t i=0; i<n && !w->failed; ++i) {
        if (i) TEXT(w,",");
        number(w,v[i]);
    }
    TEXT(w,"]");
}

static void beds(Writer *w, const int32_t *v, size_t n)
{
    TEXT(w,"[");
    for (size_t i=0; i<n && !w->failed; ++i) {
        if (i) TEXT(w,",");
        number(w,v[i]);
    }
    TEXT(w,"]");
}

static void point(Writer *w, const Env1Site *s, unsigned i)
{
    TEXT(w,"["); number(w,i%C2_COLS*C2_STEP);
    TEXT(w,","); number(w,i/C2_COLS*C2_STEP);
    TEXT(w,","); number(w,s->bed_cm[i]); TEXT(w,"]");
}

static int canonical(const Env1Site *s, Env1Sink sink, void *ctx, int with_id)
{
    if (!s || !sink) return 0;
    unsigned west=s->west, east=west+ENV1_SPAN;
    if (west && (west%C2_COLS < ENV1_MARGIN || east+ENV1_MARGIN >= C2_COUNT ||
                 (east+ENV1_MARGIN)/C2_COLS != west/C2_COLS)) return 0;
    Writer buf={.sink=sink, .ctx=ctx}, *w=&buf;
    TEXT(w,"{\"clay\":");
    if (west) {
        int64_t centre=env1_clay_centre(s);
        TEXT(w,"{\"bottom_cm\":"); number(w,centre-ENV1_CLAY_HALF_CM);
        TEXT(w,",\"cols\":"); number(w,ENV1_CLAY_COLS);
        TEXT(w,",\"richness\":"); ratings(w,s->richness,ENV1_CLAY_COUNT);
        TEXT(w,",\"rows\":"); number(w,ENV1_CLAY_ROWS);
        TEXT(w,",\"step_m\":"); number(w,ENV1_CLAY_STEP);
        TEXT(w,",\"top_cm\":"); number(w,centre+ENV1_CLAY_HALF_CM);
        TEXT(w,"}");
    } else TEXT(w,"null");
    if (with_id) {
        TEXT(w,",\"id\":\"env1-"); hex(w,s->digest); TEXT(w,"\"");
    }
    TEXT(w,",\"limits\":{\"gallery_height_cm\":"); number(w,ENV1_HEIGHT_CM);
    TEXT(w,",\"gallery_width_cm\":"); number(w,ENV1_WIDTH_CM);
    TEXT(w,",\"max_dig_m_per_crew\":"); number(w,ENV1_DIG_M);
    TEXT(w,",\"max_grade_per_mille\":"); number(w,ENV1_GRADE_PER_MILLE);
    TEXT(w,"},\"nodes\":{");
    if (west) {
        TEXT(w,"\"east\":"); point(w,s,east);
        TEXT(w,",\"pit\":"); point(w,s,east+ENV1_MARGIN);
        TEXT(w,",\"west\":"); point(w,s,west);
        TEXT(w,",\"yard\":"); point(w,s,west-ENV1_MARGIN);
    }
    TEXT(w,"},\"profile_cm\":");
    if (west) beds(w,s->bed_cm+west-ENV1_MARGIN,ENV1_PROFILE);
    else TEXT(w,"[]");
    TEXT(w,",\"rejection\":");
    if (west) TEXT(w,"null");
    else TEXT(w,"\"no qualifying dry ridge\"");
    TEXT(w,",\"seed\":"); number(w,s->seed);
    TEXT(w,",\"terrain\":{\"bed_cm\":"); beds(w,s->bed_cm,C2_COUNT);
    TEXT(w,",\"cols\":"); number(w,C2_COLS);
    TEXT(w,",\"digest\":\""); hex(w,s->terrain_digest);
    TEXT(w,"\",\"rows\":"); number(w,C2_ROWS);
    TEXT(w,",\"step_m\":"); number(w,C2_STEP);
    TEXT(w,",\"travel\":"); ratings(w,s->travel,C2_COUNT);
    TEXT(w,",\"version\":\"" C2_VERSION "\",\"water\":"); ratings(w,s->water,C2_COUNT);
    TEXT(w,"},\"version\":1}");
    flush(w);
    return !w->failed;
}

int env1_write_site(const Env1Site *s, Env1Sink sink, void *ctx)
{
    return canonical(s,sink,ctx,1);
}

static int identify(Env1Site *s, const C2Site *cells)
{
    char prefix[64];
    int len=snprintf(prefix,sizeof prefix,C2_VERSION "/%d/%d/%d/%" PRIu32 "/",
                     C2_COLS,C2_ROWS,C2_STEP,s->seed);
    if (len<=0 || (size_t)len>=sizeof prefix) return 0;
    EVP_MD_CTX *ctx=EVP_MD_CTX_new();
    if (!ctx) return 0;
    int ok = EVP_DigestInit(ctx,EVP_sha256()) == 1 &&
             EVP_DigestUpdate(ctx,prefix,(size_t)len) == 1 &&
             EVP_DigestUpdate(ctx,cells,C2_COUNT*sizeof *cells) == 1 &&
             env1_finish_hash(ctx,s->terrain_digest) &&
             EVP_DigestInit(ctx,EVP_sha256()) == 1 &&
             canonical(s,env1_hash_chunk,ctx,0) && env1_finish_hash(ctx,s->digest);
    EVP_MD_CTX_free(ctx);
    return ok;
}

Env1Status env1_make_site(uint64_t seed, Env1Site **out)
{
    const uint16_t one=1;
    if (!out || seed>UINT32_MAX || *(const unsigned char *)&one!=1) return ENV1_INVALID;
    C2Site *cells=malloc(C2_COUNT*sizeof *cells);
    if (!cells) return ENV1_MEMORY;
    if (!landscape((uint32_t)seed,cells,C2_COUNT*sizeof *cells)) {
        free(cells);
        return ENV1_TERRAIN;
    }
    Env1Site *s=calloc(1,sizeof *s);
    if (!s) { free(cells); return ENV1_MEMORY; }
    s->seed=(uint32_t)seed;
    s->west=env1_ridge(cells);
    for (unsigned i=0; i<C2_COUNT; ++i) {
        s->bed_cm[i]=cells[i].bed;
        s->water[i]=cells[i].water;
        s->travel[i]=cells[i].travel;
    }
    int ok=(!s->west || env1_fill_clay(s->seed,s->richness)) && identify(s,cells);
    free(cells);
    if (!ok) { free(s); return ENV1_IDENTITY; }
    *out=s;
    return ENV1_OK;
}
