// Direct C17 coverage. Optional argument compares every byte with the archived
// Python export for the 100 study seeds followed by the four extra seeds below.
#include "site.h"
#include "digest.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "test_site:%d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

static int matches(const uint8_t digest[32], const char *expected)
{
    char hex[65];
    for (unsigned i=0; i<32; ++i)
        snprintf(hex+2*i,3,"%02x",(unsigned)digest[i]);
    if (!strcmp(hex,expected)) return 1;
    fprintf(stderr,"digest %s expected %s\n",hex,expected);
    return 0;
}

static void ridge_boundaries(void)
{
    C2Site *a=calloc(C2_COUNT,sizeof *a);
    CHECK(a);
    CHECK(env1_ridge(a)==0);
    // Two exactly qualifying, equally ranked spans in adjacent rows.
    const unsigned first=8*C2_COLS+10, next=first+C2_COLS;
    for (unsigned i=first; i<=next; i+=C2_COLS) {
        a[i+1].bed=1;
        a[i+8].bed=700;
        a[i+15].bed=301;
        a[i+16].bed=300;
        a[i-5].slope=18;
    }
    CHECK(env1_ridge(a)==first);
    a[next+21].slope=19;
    a[first+8].bed=699;
    CHECK(!env1_ridge(a));
    a[next+21].slope=18;
    CHECK(env1_ridge(a)==next);
    a[first+8].bed=701;
    CHECK(env1_ridge(a)==first);
    for (int offset=-5; offset<=21; ++offset) {
        int index=(int)first+offset;
        a[index].water=1;
        // ENV1 checks the two outer sites and the span, not their approaches.
        int required=offset==-5 || offset==21 || (offset>=0 && offset<=16);
        CHECK(env1_ridge(a)==(required ? next : first));
        a[index].water=0;
    }
    a[first+16].bed=301;
    a[first+15].bed=302;
    CHECK(env1_ridge(a)==next);
    a[first+16].bed=300;
    a[first+1].bed=0;
    CHECK(env1_ridge(a)==next);
    a[first+1].bed=1;
    a[next-5].slope=17;
    CHECK(env1_ridge(a)==first); // the pit still sets the maximum grade
    a[next+21].slope=17;
    CHECK(env1_ridge(a)==next);
    free(a);
}

static int reject_sink(void *ctx, const char *data, size_t n)
{
    unsigned *calls=ctx;
    CHECK(data && n);
    return ++*calls < 2;
}

static void fixed_replay(void)
{
    static const int32_t profile[]={
        11566,11693,11846,12035,12245,12453,12642,12822,12999,
        13173,13321,13442,13529,13573,13582,13569,13505,13353,
        13130,12874,12628,12418,12245,12133,12099,12137,12212
    };
    Env1Site *a=NULL, *b=NULL;
    CHECK(env1_make_site(42,&a)==ENV1_OK);
    CHECK(a->west==80*161+45 && a->seed==42);
    CHECK(sizeof profile==ENV1_PROFILE*sizeof *profile);
    CHECK(!memcmp(a->bed_cm+a->west-5,profile,sizeof profile));
    CHECK(env1_clay_centre(a)==12435);
    CHECK(a->richness[0]==95 && a->richness[3]==24);
    uint8_t clay[ENV1_CLAY_COUNT];
    CHECK(env1_fill_clay(43,clay) && memcmp(clay,a->richness,sizeof clay));
    CHECK(env1_fill_clay(42,clay) && !memcmp(clay,a->richness,sizeof clay));
    CHECK(matches(a->terrain_digest,"4414268328290ae69dc7b684c17a2834b1d8cab65ad601270b2de0c8cdfc31f2"));
    CHECK(matches(a->digest,"21540adefc92b7f6e0adf38a8bc41a6d426531ffd413e98e67335aa130a35ba9"));
    unsigned calls=0;
    CHECK(!env1_write_site(a,reject_sink,&calls) && calls==2);
    CHECK(!env1_write_site(a,NULL,NULL));
    CHECK(env1_make_site(42,NULL)==ENV1_INVALID);
    b=a;
    CHECK(env1_make_site(UINT64_C(4294967296),&b)==ENV1_INVALID && b==a);
    CHECK(env1_make_site(UINT64_MAX,&b)==ENV1_INVALID && b==a);
    b=NULL;
    CHECK(env1_make_site(43,&b)==ENV1_OK);
    CHECK(memcmp(a->digest,b->digest,32) && memcmp(a->bed_cm,b->bed_cm,sizeof a->bed_cm));
    free(b);
    CHECK(env1_make_site(42,&b)==ENV1_OK);
    CHECK(b!=a && !memcmp(a,b,sizeof *a));
    // Synthetic negative odd midpoint must round down, even on C hosts.
    b->bed_cm[b->west]=-1;
    b->bed_cm[b->west+16]=-2;
    CHECK(env1_clay_centre(b)==-2 && env1_clay_centre(a)==12435);
    free(a);
    free(b);
}

typedef struct {
    EVP_MD_CTX *hash;
    FILE *reference;
    uint32_t seed;
    size_t offset;
} Comparison;

static int compare(void *ctx, const char *data, size_t n)
{
    Comparison *c=ctx;
    if (!env1_hash_chunk(c->hash,data,n)) return 0;
    if (c->reference) {
        while (n) {
            char block[4096];
            size_t wanted=n < sizeof block ? n : sizeof block;
            size_t got=fread(block,1,wanted,c->reference);
            size_t j=0;
            while (j<got && block[j]==data[j]) ++j;
            if (j!=wanted) {
                fprintf(stderr,"seed %" PRIu32 " different or missing byte %zu\n",
                        c->seed,c->offset+j);
                return 0;
            }
            data+=wanted;
            n-=wanted;
            c->offset+=wanted;
        }
    }
    return 1;
}

static void sample(FILE *reference)
{
    const uint32_t extra[]={100,123456789,UINT32_C(2147483648),UINT32_MAX};
    Comparison c={.hash=EVP_MD_CTX_new(), .reference=reference};
    CHECK(c.hash && EVP_DigestInit(c.hash,EVP_sha256())==1);
    for (unsigned k=0; k<100+sizeof extra/sizeof *extra; ++k) {
        c.seed=k<100 ? k : extra[k-100];
        c.offset=0;
        Env1Site *s=NULL;
        CHECK(env1_make_site(c.seed,&s)==ENV1_OK && s->seed==c.seed);
        int reject=k==9 || k==44 || k==57 || k==58 || k==100;
        if ((!s->west)!=reject) {
            fprintf(stderr,"unexpected ridge result at seed %" PRIu32 "\n",c.seed);
            exit(1);
        }
        if (!reject) {
            unsigned i=s->west;
            CHECK(i%161>=10 && i%161<135 && i/161>=8 && i/161<121);
            CHECK(!s->water[i-5] && !s->water[i+21]);
            for (unsigned j=i; j<=i+16; ++j) CHECK(!s->water[j]);
            CHECK(s->bed_cm[i+1]>s->bed_cm[i] && s->bed_cm[i+15]>s->bed_cm[i+16]);
            CHECK(llabs((int64_t)s->bed_cm[i]-s->bed_cm[i+16])<=300);
            CHECK(s->bed_cm[i+8]>=s->bed_cm[i]+400 && s->bed_cm[i+8]>=s->bed_cm[i+16]+400);
            for (unsigned j=0; j<41*33; ++j) CHECK(s->richness[j]<=100);
        }
        CHECK(env1_write_site(s,compare,&c) && compare(&c,"\n",1));
        free(s);
    }
    if (reference) CHECK(fgetc(reference)==EOF && !ferror(reference));
    uint8_t digest[32];
    CHECK(env1_finish_hash(c.hash,digest));
    EVP_MD_CTX_free(c.hash);
    // SHA-256 of all canonical lines captured before the port, including LF.
    CHECK(matches(digest,"95b0fca0dafc29dde706b28f32e759208c3c0bea25ef4a29325ec4c8bdf066af"));
}

int main(int argc, char **argv)
{
    if (argc>2) return 2;
    FILE *reference=NULL;
    if (argc==2 && !(reference=fopen(argv[1],"rb"))) { perror(argv[1]); return 2; }
    ridge_boundaries();
    fixed_replay();
    sample(reference);
    if (reference) CHECK(!fclose(reference));
    printf("Native site %zu bytes, C2 records %zu bytes\n",
           sizeof(Env1Site),C2_COUNT*sizeof(C2Site));
    printf("ENV1 sites passed: ridge boundaries, replay, 100 study + 4 extra seeds%s\n",
           reference ? ", full reference comparison" : "");
    return 0;
}
