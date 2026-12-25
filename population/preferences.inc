// E6: independent daily choice experiment on a seeded population.
// Values use spare traits 8..11. Temperament uses 12,1,13,14 respectively.
enum { DRIVES = 4, VALUES = 0, GAP = 1, FIT = 2, ROUTINE = 3 };
typedef struct {
    uint8_t satisfaction[DRIVES], last;
} Needs;
typedef struct {
    uint8_t reward[DRIVES], low[DRIVES], high[DRIVES], cost;
} Opportunity;
_Static_assert(sizeof(Needs) == 5 && sizeof(Opportunity) == 13, "unexpected layout");

static unsigned temperament(const Resident *p, unsigned j)
{
    static const unsigned indices[] = {TD_PATIENCE, TD_SOCIABILITY, TD_RISK_TOLERANCE, TD_PRECISION};
    return trait(p, indices[j]);
}

static int gap(const Resident *p, const Needs *state, unsigned k, int scale)
{
    int d = (int)trait(p, 8+k) * scale - state->satisfaction[k];
    return d > 0 ? d : 0;
}

void needs_start(Needs *state, uint32_t n, uint32_t seed)
{
    for (uint32_t i = 0; i < n; ++i) {
        for (unsigned k = 0; k < DRIVES; ++k)
            state[i].satisfaction[k] = draw(seed, i, 800000+k) & 15u;
        state[i].last = 0;
    }
}

// Basis points avoid platform-specific floating point decisions. Distance
// is zero inside each interval. The fit multiplier runs from 1 to ~0.30.
static int scaled_score(const Resident *p, const Needs *state, const Opportunity *a,
                     uint32_t policy, int scale)
{
    int appeal = 0, distance = 0;
    for (unsigned k = 0; k < DRIVES; ++k) {
        int drive = policy == VALUES ? (int)trait(p, 8+k) : gap(p, state, k, scale);
        appeal += drive * a->reward[k];
        if (policy >= FIT) {
            int x = (int)temperament(p, k);
            int d = x < a->low[k] ? a->low[k]-x : x > a->high[k] ? x-a->high[k] : 0;
            distance += d*d;
        }
    }
    int factor = 3000 + 7000*32/(32+distance);
    return appeal * factor - a->cost * 10000 * scale;
}

int preference_score(const Resident *p, const Needs *state, const Opportunity *a,
                     uint32_t policy)
{
    return scaled_score(p, state, a, policy, 1);
}

// One optional activity per person. A nonpositive best score means abstain.
// All policies experience the same loss, reward and daily fade rules.
typedef struct { uint8_t previous, remaining; } History;
_Static_assert(sizeof(History) == 2, "unexpected history layout");

static void advance_choices(const Resident *r, Needs *state, uint32_t n, uint32_t seed,
             const Opportunity *menu, uint32_t count, uint32_t policy,
             uint32_t loss, uint64_t *stats, History *history, unsigned slow, int bonus)
{
    // Stats: counts including rest, switches, positive gaps after decisions.
    // E6b appends active pairs, active switches, active triples and ABA returns.
    int scale = history ? 4 : 1;
    static const unsigned rates[] = {2,1,4,2};
    memset(stats, 0, (count+2+DRIVES+(history ? 4 : 0))*sizeof(*stats));
    for (uint32_t i = 0; i < n; ++i) {
        Needs *s = &state[i];
        for (unsigned k = 0; k < DRIVES; ++k) {
            unsigned fade = (slow ? rates[k] : (unsigned)scale) + (k == 1 ? loss*scale : 0);
            unsigned v = s->satisfaction[k];
            s->satisfaction[k] = v > fade ? v-fade : 0;
        }
        unsigned selected = 0;
        int best = 0;
        for (unsigned j = 0; j < count; ++j) {
            int score = scaled_score(&r[i], s, &menu[j], policy, scale);
            if (history && s->last == j+1)
                score += bonus * history[i].remaining * 10000 * scale;
            // Changing the previous plan costs four score units. Rest
            // remains available for free. Menu slots never change identity.
            if (policy == ROUTINE && s->last && s->last != j+1) score -= 40000;
            if (score > best || (score == best && score > 0 &&
                draw(seed, i, 810001+j) > draw(seed, i, 810000+selected))) {
                best = score;
                selected = j+1;
            }
        }
        ++stats[selected];
        stats[count+1] += selected != s->last;
        if (history) {
            History *h = &history[i];
            uint64_t *pairs = stats + count+2+DRIVES;
            if (selected && s->last) {
                ++pairs[0];
                pairs[1] += selected != s->last;
                if (h->previous) {
                    ++pairs[2];
                    pairs[3] += selected != s->last && selected == h->previous;
                }
            }
            // Continuing consumes a day. Renewal must win without a bonus.
            h->remaining = !selected || !bonus ? 0 :
                selected == s->last && h->remaining ? h->remaining-1 : 2;
            h->previous = s->last;
        }
        s->last = selected;
        for (unsigned k = 0; k < DRIVES; ++k) {
            unsigned value = s->satisfaction[k];
            if (selected) value += (slow ? rates[k] : (unsigned)scale) * menu[selected-1].reward[k];
            s->satisfaction[k] = value < 15u*scale ? value : 15u*scale;
            stats[count+2+k] += gap(&r[i], s, k, scale);
        }
    }
}

void choices(const Resident *r, Needs *state, uint32_t n, uint32_t seed,
             const Opportunity *menu, uint32_t count, uint32_t policy,
             uint32_t loss, uint64_t *stats)
{
    advance_choices(r,state,n,seed,menu,count,policy,loss,stats,NULL,0,0);
}

// E6b uses quarter points for satisfaction and gaps, whole points for loss.
void dynamics(const Resident *r, Needs *state, uint32_t n, uint32_t seed,
              const Opportunity *menu, uint32_t count, uint32_t loss,
              uint64_t *stats, History *history, unsigned slow, int bonus)
{
    advance_choices(r,state,n,seed,menu,count,FIT,loss,stats,history,slow,bonus);
}

// E5 bridge. Project general values into the existing interest slots once,
// on a disposable clone only. Retain E5's background, audience and attention
// adjustments. No temperament multiplier here (social already uses trait 1).
void project_interests(Resident *r, uint32_t n, const Opportunity *topics)
{
    for (uint32_t i = 0; i < n; ++i) {
        for (unsigned t = 0; t < TOPICS; ++t) {
            unsigned sum = 0, weight = 0;
            for (unsigned k = 0; k < DRIVES; ++k) {
                unsigned w = topics[t].reward[k];
                sum += trait(&r[i],8+k)*w;
                weight += w;
            }
            unsigned value = weight ? (sum + weight/2)/weight : 0;
            unsigned j = 2+t;
#ifdef WIDE
            r[i].traits[j] = value;
#else
            unsigned shift = 4*j;
            r[i].traits[0] = (r[i].traits[0] & ~(15u << shift)) | (value << shift);
#endif
        }
    }
}
