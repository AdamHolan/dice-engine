// E8a. Two bytes per slot. Each tier is in most-recent-first order.
// Local identities are one-based. Zero strength means the slot is empty.
typedef struct { uint8_t peer, strength; } Slot;
_Static_assert(sizeof(Slot)==2,"slot size");
enum { MATRIX, VOTE, AGE_SLOTS, TWO_TIER, SMALL_TIER, PACK2, PACK3, PACK4 };

static void fade_slots(Slot *s, unsigned n)
{
    unsigned used=0;
    for (unsigned i=0; i<n; ++i)
        if (s[i].strength>1) s[used++]=(Slot){s[i].peer,s[i].strength-1};
    memset(s+used,0,(n-used)*sizeof(*s));
}

static unsigned locate(const Slot *s, unsigned n, unsigned peer)
{
    for (unsigned i=0; i<n; ++i)
        if (s[i].strength && s[i].peer==peer) return i;
    return n;
}

// Insert at front. Evict the oldest weakest entry when full.
static void remember(Slot *s, unsigned n, unsigned peer, unsigned initial, int vote)
{
    unsigned k=locate(s,n,peer);
    if (k<n) initial=s[k].strength+1;
    else {
        k=n-1;
        for (unsigned i=0; i<n; ++i)
            if (s[i].strength<=s[k].strength) k=i;
        if (vote && s[k].strength) {
            fade_slots(s,n);
            return;
        }
    }
    memmove(s+1,s,k*sizeof(*s));
    s[0]=(Slot){peer,initial};
}

static unsigned compact_choice(Slot *s, unsigned mode, unsigned day, unsigned peer)
{
    unsigned recent=mode==TWO_TIER ? 4 : mode==SMALL_TIER ? 2 : 0;
    unsigned durable=mode==SMALL_TIER ? 4 : 8;
    Slot *longer=s+recent;
    if (mode!=VOTE && day%30==0) fade_slots(longer,durable);
    if (recent && day%7==0) fade_slots(s,recent);
    if (peer) {
        if (!recent || locate(longer,durable,peer)<durable)
            remember(longer,durable,peer,1,mode==VOTE);
        else {
            unsigned k=locate(s,recent,peer);
            if (k==recent) remember(s,recent,peer,1,0);
            else {
                memmove(s+k,s+k+1,(recent-k-1)*sizeof(*s));
                s[recent-1]=(Slot){0};
                remember(longer,durable,peer,2,0);
            }
        }
    }
    unsigned best=0,score=0;
    for (unsigned i=0; i<recent+durable; ++i)
        if (s[i].strength>score) {
            best=s[i].peer;
            score=s[i].strength;
        }
    return best;
}

// Direct addressing retains all identities. Saturate rather than wrap.
// A field straddles at most two bytes and the final field ends at a byte boundary.
static unsigned packed_count(uint8_t *row, unsigned bits, unsigned peer, int add)
{
    unsigned offset=peer*bits, shift=offset%8, mask=(1u<<bits)-1;
    uint8_t *p=row+offset/8;
    unsigned word=p[0];
    if (shift+bits>8) word |= (unsigned)p[1]<<8;
    unsigned value=(word>>shift)&mask;
    if (add && value<mask) {
        word += 1u<<shift;
        p[0]=(uint8_t)word;
        if (shift+bits>8) p[1]=(uint8_t)(word>>8);
        ++value;
    }
    return value;
}

// One meeting per person per day from the existing stable E7d shuffler.
// Trials last <=255 days. Empty memories retain the current contact routing
// slot as fallback. That slot does not add strength to subsequent meetings.
static void venue_day(Resident *r, const Worker *w, unsigned n, unsigned seed,
                unsigned day, unsigned mode, uint8_t *actions, uint8_t *meetings,
                uint8_t *memory, uint32_t *snapshot, const Visit *visits)
{
    capture_actions(w,n,actions);
    uint8_t labels[BLOCK];
    unsigned pairing=9 | (mode & LOCAL_PAIRS);
    mode &= 7u;
    unsigned slots=mode==TWO_TIER ? 12 : mode==SMALL_TIER ? 6 : 8;
    for (unsigned base=0; base<n; base+=BLOCK) {
        unsigned size=n-base<BLOCK ? n-base : BLOCK;
        unsigned peer[BLOCK];
        for (unsigned i=0; i<size; ++i) peer[i]=BLOCK;
        if (visits) {
            for (unsigned i=0; i<size; ++i) {
                unsigned u=base+i,action=actions[u];
                labels[i]=action ? visits[5*u+action-1].venue : 0;
            }
        }
        pair_day(r,seed,visits ? labels : actions+base,day-1,base,size,pairing,NULL,peer,NULL);
        for (unsigned i=0; i<size; ++i) {
            unsigned u=base+i,old=r[u].contact[1],choice=0;
            unsigned met=peer[i]==BLOCK ? 0 : peer[i]+1;
            snapshot[u]=old;
            meetings[u]=met;
            if (mode>=PACK2) {
                unsigned bits=2+mode-PACK2;
                uint8_t *row=memory+u*(BLOCK/8)*bits;
                if (met) {
                    unsigned value=packed_count(row,bits,met-1,1);
                    if (old<base || old>=base+size ||
                        value>=packed_count(row,bits,old-base,0)) choice=met;
                }
            } else if (mode==MATRIX) {
                uint8_t *row=memory+u*BLOCK;
                if (met) {
                    unsigned strength=++row[met-1];
                    if (old<base || old>=base+size || strength>=row[old-base]) choice=met;
                }
            } else {
                choice=compact_choice((Slot *)memory+u*slots,mode,day,met);
            }
            if (choice) r[u].contact[1]=base+choice-1;
        }
    }
}

void closure_cohort(unsigned n, unsigned seed, uint8_t *out)
{
    for (unsigned i=0; i<n; ++i) out[i]=draw(seed,i,860000)%4==0;
}

void memory_day(Resident *r, const Worker *w, unsigned n, unsigned seed,
                unsigned day, unsigned mode, uint8_t *actions, uint8_t *meetings,
                uint8_t *memory, uint32_t *snapshot)
{
    venue_day(r,w,n,seed,day,mode,actions,meetings,memory,snapshot,NULL);
}

// C8. Replay an immutable day-major encounter trace for one local block.
// Memory is caller-owned scratch. The active choice is one-based, zero
// means no learned contact. Stagger maintenance by stable resident ID.
unsigned familiarity_width(unsigned policy)
{
    const unsigned widths[]={64,64,64,16,16,12};
    return policy<sizeof(widths)/sizeof(*widths) ? widths[policy] : 0;
}

int familiarity_replay(unsigned policy, unsigned n, unsigned days,
                       const uint8_t *trace, uint8_t *memory, uint8_t *out,
                       uint8_t *history_required)
{
    unsigned width=familiarity_width(policy);
    if (!width || !n || n>BLOCK || !days || days>255 || !trace || !memory || !out)
        return 0;
    memset(memory,0,width*n);
    for (unsigned day=1; day<=days; ++day) {
        for (unsigned i=0; i<n; ++i) {
            unsigned k=(day-1)*n+i, peer=trace[k];
            if (peer>n || peer==i+1) return 0;
            uint8_t *row=memory+i*width;
            unsigned clock=day+i;
            unsigned best=day==1 ? 0 : out[k-n];
            if (history_required) history_required[k]=0;
            if (policy>=3) {
                unsigned mode=policy==5 ? SMALL_TIER : AGE_SLOTS;
                unsigned tick=policy==3 ? 1 : clock;
                // Compare the same meeting with this peer's memory removed.
                // A gap inside the recency list must not change eviction order.
                int check=history_required && peer && peer!=best;
                Slot shadow[8];
                if (check) {
                    memcpy(shadow,row,width);
                    for (unsigned j=0; j<width/sizeof(Slot); ++j)
                        if (shadow[j].peer==peer) shadow[j]=(Slot){0};
                }
                out[k]=compact_choice((Slot *)row,mode,tick,peer);
                if (check && out[k]==peer)
                    history_required[k]=compact_choice(shadow,mode,tick,peer)!=peer;
                continue;
            }
            if (policy && clock%(policy==1 ? 60 : 30)==0) {
                // Subtract one independently from every positive nibble.
                // This preserves the ordering until all counts reach zero.
                for (unsigned j=0; j<width; ++j) {
                    unsigned v=row[j];
                    row[j]=v-!!(v&15u)-16u*!!(v&240u);
                }
                if (best && !packed_count(row,4,best-1,0)) best=0;
            }
            if (peer) {
                unsigned value=packed_count(row,4,peer-1,1);
                unsigned rival=best ? packed_count(row,4,best-1,0) : 0;
                // A fresh count of one wins ties. Only a stronger rival
                // makes a retained count necessary for this switch.
                if (history_required && best!=peer && value>=rival && rival>1)
                    history_required[k]=1;
                if (value>=rival) best=peer;
            }
            out[k]=best;
        }
    }
    return 1;
}
