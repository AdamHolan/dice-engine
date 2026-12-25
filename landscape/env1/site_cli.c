#include "site.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int output(void *ctx, const char *data, size_t n)
{
    return fwrite(data,1,n,ctx)==n;
}

static int emit(uint32_t seed)
{
    Env1Site *site=NULL;
    Env1Status status=env1_make_site(seed,&site);
    if (status!=ENV1_OK) {
        fprintf(stderr,"site %" PRIu32 " failed (%d)\n",seed,status);
        return 0;
    }
    int ok=env1_write_site(site,output,stdout) && putchar('\n')!=EOF;
    free(site);
    if (!ok) fprintf(stderr,"cannot write site %" PRIu32 "\n",seed);
    return ok;
}

static int parse(const char *arg, uint32_t *seed)
{
    if (!*arg) return 0;
    uint64_t n=0;
    for (const char *p=arg; *p; ++p) {
        if (*p<'0' || *p>'9') return 0;
        n=10*n+(unsigned)(*p-'0');
        if (n>UINT32_MAX) return 0;
    }
    *seed=(uint32_t)n;
    return 1;
}

int main(int argc, char **argv)
{
    int sample=argc>1 && !strcmp(argv[1],"--sample");
    int first=sample ? 2 : 1;
    if (argc==1) {
        fprintf(stderr,"usage: %s [--sample] [uint32-seed ...]\n",argv[0]);
        return 2;
    }
    for (int i=first; i<argc; ++i) {
        uint32_t seed;
        if (!parse(argv[i],&seed)) {
            fprintf(stderr,"invalid seed: %s\n",argv[i]);
            return 2;
        }
    }
    if (sample) {
        for (unsigned i=0; i<100; ++i)
            if (!emit(i)) return 1;
    }
    for (int i=first; i<argc; ++i) {
        uint32_t seed;
        if (!parse(argv[i],&seed) || !emit(seed)) return 1;
    }
    if (fflush(stdout)==EOF) { perror("site output"); return 1; }
    return 0;
}
