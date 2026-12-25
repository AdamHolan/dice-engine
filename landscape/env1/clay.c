// Compatibility with the frozen ENV1 random.Random(str, version=2) stream.
// This generator is only for a synthetic clay field, independent of terrain.
#include "site.h"
#include "digest.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { WORDS=624, OFFSET=397 };
typedef struct { uint32_t words[WORDS]; unsigned next; } Twister;

static int seed_clay(Twister *rng, uint32_t seed)
{
    unsigned char bytes[32+64];
    int len = snprintf((char *)bytes, 32, "ENV1/clay/%" PRIu32, seed);
    if (len <= 0 || len >= 32) return 0;
    unsigned char hash[64];
    if (!SHA512(bytes, (size_t)len, hash)) return 0;
    memcpy(bytes+len, hash, sizeof hash);

    // Split the big-endian integer (label || digest) into low words first.
    uint32_t key[sizeof bytes/4] = {0};
    unsigned n = (unsigned)len + sizeof hash;
    for (unsigned i=0; i<n; ++i)
        key[i/4] |= (uint32_t)bytes[n-1-i] << (8*(i%4));

    // MT19937 array initialization. Unsigned word arithmetic wraps at 32 bits.
    uint32_t *w = rng->words;
    w[0] = 19650218;
    for (unsigned i=1; i<WORDS; ++i)
        w[i] = 1812433253u * (w[i-1] ^ (w[i-1] >> 30)) + i;
    unsigned i=1, j=0;
    for (unsigned k=0; k<WORDS; ++k) {
        w[i] = (w[i] ^ (1664525u * (w[i-1] ^ (w[i-1] >> 30)))) + key[j] + j;
        if (++i == WORDS) { w[0] = w[WORDS-1]; i = 1; }
        if (++j == (n+3)/4) j = 0;
    }
    for (unsigned k=1; k<WORDS; ++k) {
        w[i] = (w[i] ^ (1566083941u * (w[i-1] ^ (w[i-1] >> 30)))) - i;
        if (++i == WORDS) { w[0] = w[WORDS-1]; i = 1; }
    }
    w[0] = 0x80000000u;
    rng->next = WORDS;
    return 1;
}

static unsigned draw7(Twister *rng)
{
    uint32_t *w = rng->words;
    if (rng->next == WORDS) {
        for (unsigned i=0; i<WORDS; ++i) {
            uint32_t x = (w[i] & 0x80000000u) | (w[(i+1)%WORDS] & 0x7fffffffu);
            w[i] = w[(i+OFFSET)%WORDS] ^ (x >> 1) ^ ((x & 1) ? 0x9908b0dfu : 0);
        }
        rng->next = 0;
    }
    uint32_t x = w[rng->next++];
    x ^= x >> 11;
    x ^= (x << 7) & 0x9d2c5680u;
    x ^= (x << 15) & 0xefc60000u;
    x ^= x >> 18;
    return x >> 25;
}

int env1_fill_clay(uint32_t seed, uint8_t richness[static ENV1_CLAY_COUNT])
{
    Twister rng;
    if (!seed_clay(&rng, seed)) return 0;
    for (unsigned i=0; i<ENV1_CLAY_COUNT; ++i) {
        unsigned r;
        do { r = draw7(&rng); } while (r > 100);
        richness[i] = (uint8_t)r;
    }
    return 1;
}
