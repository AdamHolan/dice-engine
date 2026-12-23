// C1. Dense all-pairs tables for a small village only. Entries are
// nonnegative seconds, with zero indicating no edge off the diagonal.
// Shortest ties keep the earlier route in node order.
int village_routes(uint32_t *seconds, uint32_t *next, unsigned n)
{
    if (!n || n>512) return 0;
    const unsigned inf=UINT32_MAX/2;
    for (unsigned i=0; i<n; ++i) {
        for (unsigned j=0; j<n; ++j) {
            unsigned k=i*n+j;
            if (seconds[k]>86400) return 0;
            if (i==j) seconds[k]=0;
            else if (!seconds[k]) seconds[k]=inf;
            next[k]=seconds[k]==inf ? n : j;
        }
    }
    for (unsigned k=0; k<n; ++k)
        for (unsigned i=0; i<n; ++i) {
            unsigned first=seconds[i*n+k];
            if (first==inf) continue;
            for (unsigned j=0; j<n; ++j) {
                unsigned via=first+seconds[k*n+j];
                if (via>=seconds[i*n+j]) continue;
                seconds[i*n+j]=via;
                next[i*n+j]=next[i*n+k];
            }
        }
    return 1;
}

void village_day(Resident *r, const Worker *w, unsigned n, unsigned seed,
                 unsigned day, unsigned mode, uint8_t *actions, uint8_t *meetings,
                 uint8_t *memory, uint32_t *snapshot, const Visit *visits)
{
    venue_day(r,w,n,seed,day,mode,actions,meetings,memory,snapshot,visits);
}
