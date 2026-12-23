// E7c. Learn one directed local contact from a day-major activity trace.
// Fit one block at a time. Counts last only during fitting (at most 32 days).
void capture_actions(const Worker *w, uint32_t n, uint8_t *out)
{
    for (uint32_t i=0; i<n; ++i) out[i] = w[i].needs.last;
}

static int eligible_peer(const Resident *r, unsigned i, unsigned j)
{
    return r[i].household!=r[j].household &&
        r[i].contact[2]!=j && r[i].contact[3]!=j;
}

static void record_pair(const Resident *r, unsigned base, unsigned i, unsigned j,
                        unsigned mode, uint8_t counts[][BLOCK], unsigned *best, unsigned *total)
{
    for (unsigned side=0; side<2; ++side) {
        unsigned u=side?i:j,v=side?j:i;
        if (!eligible_peer(r,base+u,base+v)) continue;
        if (total) ++total[u];
        if (mode>=2) ++counts[u][v];
        // Most recent meeting breaks frequency ties.
        if (mode<=2 || best[u]==BLOCK || counts[u][v]>=counts[u][best[u]])
            best[u]=v;
    }
}

// E8b. Pair within fixed spans of 2,4,...,128 shuffled positions. Only
// unmatched attendees advance. Removing a leaf toggles parity on one
// ancestor path, changing at most one edge per level before eligibility.
enum { LOCAL_PAIRS=16, VENUES=6 };
static void hierarchical_pairs(const Resident *r, unsigned base, unsigned size,
                               unsigned mode, const unsigned *order, const uint8_t *labels,
                               uint8_t counts[][BLOCK], unsigned *best, unsigned *total)
{
    uint8_t positions[VENUES+1][BLOCK];
    unsigned length[VENUES+1]={0};
    for (unsigned k=0; k<size; ++k) {
        unsigned label=labels[order[k]];
        if (label && label<=VENUES) positions[label][length[label]++]=k;
    }
    for (unsigned label=1; label<=VENUES; ++label) {
        uint8_t *pos=positions[label];
        unsigned n=length[label];
        for (unsigned span=2; n>1 && span<=BLOCK; span*=2) {
            unsigned left=0;
            for (unsigned k=0; k<n; ++k) {
                unsigned first=pos[k];
                if (k+1<n && (first ^ pos[k+1])<span) {
                    unsigned second=pos[++k];
                    record_pair(r,base,order[first],order[second],mode,counts,best,total);
                } else pos[left++]=first;
            }
            n=left;
        }
    }
}

static void pair_day(const Resident *r, unsigned seed, const uint8_t *actions,
                     unsigned day, unsigned base, unsigned size, unsigned mode,
                     uint8_t counts[][BLOCK], unsigned *best, unsigned *total)
{
    // E7d flag 8 shuffles the whole block before skipping absentees.
    // One absence then cannot change the order in unrelated activities.
    unsigned local = mode & LOCAL_PAIRS;
    unsigned stable = local || (mode & 8u);
    mode &= 7u;
    unsigned order[BLOCK],active=0,waiting[VENUES+1]={0};
    uint8_t labels[BLOCK];
    for (unsigned i=0; i<size; ++i) {
        labels[i] = actions[i];
        if (stable || (labels[i] && labels[i]<=VENUES)) order[active++] = i;
    }
    // Same attendance and same pairing order in both treatments.
    if (mode==4) {
        for (unsigned k=active; k>1; --k) {
            unsigned i=order[k-1],j=order[draw(seed,base+k,850000+day)%k];
            uint8_t tmp=labels[i]; labels[i]=labels[j]; labels[j]=tmp;
        }
    }
    for (unsigned k=active; k; --k) {
        unsigned pos=draw(seed,base+k,840000+day)%k;
        unsigned i=order[pos],label=labels[i];
        order[pos]=order[k-1];
        if (local) {
            order[k-1]=i;
            continue;
        }
        if (!label || label>VENUES) continue;
        if (!waiting[label]) {
            waiting[label]=i+1;
            continue;
        }
        unsigned j=waiting[label]-1;
        waiting[label]=0;
        record_pair(r,base,i,j,mode,counts,best,total);
    }
    if (local) hierarchical_pairs(r,base,size,mode,order,labels,counts,best,total);
}

// 0 fixed, 1 last encounter, 2 last with memory, 3 strongest, 4 shuffled strongest.
// Output per resident: selected contact, encounters with them, total eligible meetings.
void encounter_links(const Resident *r, uint32_t n, uint32_t seed, const uint8_t *trace,
                     unsigned mode, uint32_t *out)
{
    for (unsigned base=0; base<n; base+=BLOCK) {
        unsigned size = n-base<BLOCK ? n-base : BLOCK;
        uint8_t counts[BLOCK][BLOCK] = {{0}};
        unsigned best[BLOCK],total[BLOCK] = {0};
        for (unsigned i=0; i<size; ++i) best[i] = BLOCK;
        for (unsigned day=0; day<32 && mode; ++day) {
            pair_day(r,seed,trace+day*n+base,day,base,size,mode,counts,best,total);
        }
        for (unsigned i=0; i<size; ++i) {
            unsigned j=best[i];
            out[3*(base+i)]=j==BLOCK ? r[base+i].contact[1] : base+j;
            out[3*(base+i)+1]=j==BLOCK ? 0 : counts[i][j];
            out[3*(base+i)+2]=total[i];
        }
    }
}

// E7d. Snapshot the local link used for today's reports before updating it.
// best is one-based within a block. Frequency counters support <=255 days.
void feedback_links(Resident *r, const Worker *w, unsigned n, unsigned seed,
                    unsigned day, unsigned mode, uint8_t *actions, uint8_t *prior,
                    uint8_t counts[][BLOCK], uint32_t *snapshot)
{
    capture_actions(w,n,actions);
    if (!mode) return;
    for (unsigned base=0; base<n; base+=BLOCK) {
        unsigned size = n-base<BLOCK ? n-base : BLOCK;
        unsigned best[BLOCK];
        for (unsigned i=0; i<size; ++i) {
            snapshot[base+i] = r[base+i].contact[1];
            unsigned v = prior[base+i];
            best[i] = v ? v-1 : BLOCK;
        }
        pair_day(r,seed,actions+base,day-1,base,size,mode,counts ? counts+base : NULL,best,NULL);
        for (unsigned i=0; i<size; ++i) {
            if (best[i]==BLOCK) continue;
            prior[base+i] = best[i]+1;
            r[base+i].contact[1] = base+best[i];
        }
    }
}

// E8b diagnostic. Replay one block with the same order before and after
// removing each attendee. Count others whose eligible encounter changes.
void absence_probe(const Resident *r, unsigned seed, unsigned day, unsigned size,
                   const uint8_t *actions, unsigned local, uint32_t *out)
{
    if (size>BLOCK) return;
    unsigned before[BLOCK], after[BLOCK], mode=9|(local ? LOCAL_PAIRS : 0);
    uint8_t copy[BLOCK];
    memcpy(copy,actions,size);
    for (unsigned i=0; i<size; ++i) before[i]=BLOCK;
    pair_day(r,seed,actions,day,0,size,mode,NULL,before,NULL);
    for (unsigned i=0; i<size; ++i) {
        out[i]=0;
        if (!actions[i]) continue;
        copy[i]=0;
        for (unsigned j=0; j<size; ++j) after[j]=BLOCK;
        pair_day(r,seed,copy,day,0,size,mode,NULL,after,NULL);
        copy[i]=actions[i];
        for (unsigned j=0; j<size; ++j)
            if (i!=j && before[j]!=after[j]) ++out[i];
    }
}
