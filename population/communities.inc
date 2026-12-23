// E5 derived data. Recreate from the pinned seed and population on reload.
enum { ORIGINS = 1, INTERESTS = 2, BULLETINS = 4, NOTICE = 8, NOTICE_DAY = PAYDAY + 2 };
typedef struct { uint8_t member, origin; } Community;
_Static_assert(sizeof(Community) == 2, "unexpected padding");

static uint32_t group_id(const Resident *r, uint32_t i, uint32_t n,
                         uint32_t seed, unsigned t)
{
    if (t == 2) return i / BLOCK;
    if (t == 1 || t == 4) return association(i, n, seed);
    return r[i].workplace;
}

static int publishable(unsigned t)
{
    // Festival and musician announcements by associations, planning by workplaces.
    return t == 1 || t == 3 || t == 4;
}

int communities(const Resident *r, Community *c, uint32_t n, uint32_t seed, unsigned flags)
{
    uint32_t *ids = malloc(n * sizeof(*ids));
    if (!ids) return 0;
    memset(c, 0, n * sizeof(*c));
    for (unsigned t = 1; t < TOPICS; ++t) {
        uint8_t bit = 1u << t;
        uint32_t inside = 0, outside = n;
        for (uint32_t i = 0; i < n; ++i) {
            int member = draw(seed, group_id(r, i, n, seed, t), 700000 + t) % 4 == 0;
            int exposed = initial(seed, i, t);
            if (member) c[i].member |= bit;
            if (exposed) c[i].origin |= bit;
            if (member && !exposed) ids[inside++] = i;
            if (!member && exposed) ids[--outside] = i;
        }
        if (!(flags & ORIGINS)) continue;
        // Move outside exposures to unused inside seats without replacement.
        // Small groups may fill completely. Surplus exposures stay outside.
        while (inside && outside < n) {
            uint32_t a = draw(seed, inside, 710000 + t) % inside;
            uint32_t b = outside + draw(seed, outside, 720000 + t) % (n-outside);
            c[ids[b]].origin &= ~bit;
            c[ids[a]].origin |= bit;
            ids[a] = ids[--inside];
            ids[b] = ids[outside++];
        }
    }
    free(ids);
    return 1;
}

static int exposed(const Community *c, uint32_t seed, uint32_t i, unsigned t)
{
    return c ? !!(c[i].origin & (1u << t)) : initial(seed, i, t);
}

static unsigned interest(const Resident *r, const Community *c, uint32_t i,
                         unsigned t, unsigned flags, uint32_t seed)
{
    unsigned base = trait(&r[i], 2+t);
    if (!t || !(flags & INTERESTS)) return base;
    // Personal taste, a household preference and the topic cohort. A
    // quarter of groups have high affinity, keeping the mean near 7.5.
    unsigned household = draw(seed, r[i].household, 740000 + t) & 15u;
    unsigned affinity = (c[i].member & (1u << t)) ? 15 : 5;
    unsigned round = 2 + (draw(seed, i, 750000 + t) & 1u);
    return (3 * base + household + 2 * affinity + round) / 6;
}

// An eligible group can only publish what at least one member already knew.
// Store the internal contributor one-based plus n to distinguish the channel.
// No same-day forwarding. The notice does not use a personal speaking slot.
static void bulletins(const Resident *r, News *news, const Community *c,
                      uint32_t n, uint32_t seed, Journal *log, uint32_t *sources)
{
    for (unsigned t = 1; t < TOPICS; ++t) {
        if (!publishable(t)) continue;
        memset(sources, 0, (n/20+2)*sizeof(*sources));
        for (uint32_t i = 0; i < n; ++i) {
            if (!(c[i].member & (1u << t))) continue;
            Memory m = recall(r, news, i, t);
            if (!m.day || m.day >= NOTICE_DAY) continue;
            uint32_t group = group_id(r, i, n, seed, t);
            if (!sources[group]) sources[group] = i+1;
        }
        for (uint32_t i = 0; i < n; ++i) {
            if (!(c[i].member & (1u << t)) || recall(r, news, i, t).day) continue;
            uint32_t src = sources[group_id(r, i, n, seed, t)];
            if (src && draw(seed, i, 730000+t) % 2 == 0) {
                news[i].item[t-1] = (Memory){NOTICE_DAY, n+src};
                emit(log, NOTICE, NOTICE_DAY, i, src-1, t);
            }
        }
    }
}

// Per topic and cohort: population, initial exposures, personal reports, notices.
void community_counts(const News *news, const Community *c, uint32_t n, uint32_t *out)
{
    memset(out, 0, 40*sizeof(*out));
    for (uint32_t i = 0; i < n; ++i) {
        for (unsigned t = 1; t < TOPICS; ++t) {
            int in = !!(c[i].member & (1u << t));
            uint32_t *row = out + 8*(t-1) + 4*in;
            uint32_t src = news[i].item[t-1].source;
            ++row[0];
            if (src) ++row[src == i+1 ? 1 : src > n ? 3 : 2];
        }
    }
}
