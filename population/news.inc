// Optional E4 state. Payroll stays in the original resident for E1–E3 parity.
// The other five reports have independent acquisition dates and sources.
enum { TOPICS = 6, PARALLEL = 1, SHARED = 2, INITIAL = 6, RELAY = 7 };
typedef struct { uint32_t day, source; } Memory;
typedef struct { Memory item[TOPICS - 1]; } News;
_Static_assert(sizeof(News) == 40, "unexpected news padding");

static Memory recall(const Resident *r, const News *news, uint32_t i, unsigned topic)
{
    if (topic) return news[i].item[topic - 1];
    return (Memory){r[i].heard, r[i].source};
}

// Matched abstract exposures. An initial listener knows the report, including
// its uncertainty, and need not have witnessed its subject.
static int initial(uint32_t seed, uint32_t i, unsigned topic)
{
    return draw(seed, i, 500000 + topic) % 10 == 0;
}

#include "communities.inc"

static void deliver(Resident *r, News *news, uint32_t i, uint32_t recipient,
                    unsigned topic, uint32_t day, Journal *log)
{
    if (topic) news[recipient].item[topic-1] = (Memory){day, i+1};
    else {
        r[recipient].heard = day;
        r[recipient].source = i+1;
    }
    emit(log, topic ? RELAY : REPORT, day, recipient, i, topic);
}

// Independent modes permit one outgoing report per topic. Shared mode ranks
// eligible reports, with deterministic tie-breaking, for one outgoing slot.
// Recipients cannot forward on the same day. The first source is retained.
void social(Resident *r, uint32_t n, uint32_t day, uint32_t seed,
            uint32_t rules, Journal *log, News *news, uint32_t mode,
            const Community *c, unsigned flags, uint32_t *sources)
{
    if (day < PAYDAY) return;
    if (day == PAYDAY) {
        if (mode) {
            for (uint32_t i = 0; i < n; ++i)
                for (unsigned t = 1; t < TOPICS; ++t)
                    if (exposed(c, seed, i, t)) {
                        news[i].item[t-1] = (Memory){day, i+1};
                        emit(log, INITIAL, day, i, i, t);
                    }
        }
        return;
    }
    if ((flags & BULLETINS) && day == NOTICE_DAY)
        bulletins(r, news, c, n, seed, log, sources);
    for (uint32_t i = 0; i < n; ++i) {
        const Resident *p = &r[i];
        uint32_t best = 0, recipient = 0;
        unsigned choice = 0;
        for (unsigned t = 0; t < (mode ? TOPICS : 1); ++t) {
            Memory m = recall(r, news, i, t);
            if (!m.day || m.day >= day) continue;
            uint32_t age = day - m.day;
            int direct = m.source == i + 1;
            int renewed = t == 0 && (rules & RENEW) && direct && day == SETTLEMENT + 1;
            if (!renewed && age > 1 + trait(p, 1) / 4) continue;
            uint32_t key = day + 1000000u * t;
            unsigned link = age == 1 ? 0 : 1 + draw(seed, i, 100 + key) % 3;
            uint32_t target = p->contact[link];
            if (recall(r, news, target, t).day) continue;
            const Resident *q = &r[target];
            int home = p->household == q->household;
            unsigned score = 1;
            if (rules & RELEVANCE) {
                // A first-hand warning about household income takes priority.
                score = t == 0 && direct && home ? 100 :
                    5 + trait(p, 1) + interest(r, c, i, t, flags, seed)
                    + 2 * interest(r, c, target, t, flags, seed)
                    + 10 * direct + 6 * home;
                if (draw(seed, i, 200000 + key) % 100 >= score) continue;
            }
            if ((rules & DECAY) && !renewed && day > PAYDAY + 1 &&
                draw(seed, i, 400000 + key) % (4 + day - PAYDAY - 1) >= 4) continue;
            if (mode != SHARED) {
                deliver(r, news, i, target, t, day, log);
                continue;
            }
            uint32_t rank = score * 65536u + (draw(seed, i, 600000 + key) & 65535u);
            if (rank > best) {
                best = rank;
                recipient = target;
                choice = t;
            }
        }
        if (best) deliver(r, news, i, recipient, choice, day, log);
    }
}

// Contact slot 1 may have changed since delivery in E7d.
static int linked_at(const Resident *r, uint32_t n, unsigned src, unsigned dst,
                     unsigned day, const uint32_t *history)
{
    for (unsigned j=0; j<LINKS; ++j) {
        unsigned peer = history && j==1 ? history[(size_t)(day-1)*n+src] : r[src].contact[j];
        if (peer==dst) return 1;
    }
    return 0;
}

int validate_news_at(const Resident *r, const News *news, uint32_t n,
                  uint32_t seed, uint32_t day, uint32_t mode, const Community *c, unsigned flags, const uint32_t *history)
{
    // A resident can forward at most once on each day in shared mode.
    // Validate source chronology here. Tests audit the journal's daily budget.
    for (uint32_t i = 0; i < n; ++i) {
        for (unsigned t = 1; t < TOPICS; ++t) {
            Memory m = recall(r, news, i, t);
            int origin = day >= PAYDAY && exposed(c, seed, i, t);
            if (!m.day) {
                if (origin || m.source) return 0;
                continue;
            }
            if (m.day < PAYDAY || m.day > day || !m.source || m.source > 2*n) return 0;
            if (origin) {
                if (m.day != PAYDAY || m.source != i+1) return 0;
                continue;
            }
            uint32_t src = m.source - 1;
            int notice = src >= n;
            if (notice) {
                src -= n;
                if (!(flags & BULLETINS) || !publishable(t) || m.day != NOTICE_DAY ||
                    !(c[i].member & (1u << t)) || draw(seed, i, 730000+t) % 2 ||
                    group_id(r, i, n, seed, t) != group_id(r, src, n, seed, t)) return 0;
            }
            Memory prior = recall(r, news, src, t);
            if (!prior.day || prior.day >= m.day) return 0;
            if (notice) continue;
            if (!linked_at(r,n,src,i,m.day,history)) return 0;
        }
    }
    return mode == SHARED || mode == PARALLEL;
}

// One row per synthetic block, two counters per topic (initial and total).
void news_counts(const Resident *r, const News *news, uint32_t n, uint32_t *counts, uint32_t stride)
{
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t block = stride == 1 ? i / BLOCK : (i / 4) % stride;
        for (unsigned t = 0; t < TOPICS; ++t) {
            Memory m = recall(r, news, i, t);
            uint32_t *pair = counts + (block*TOPICS + t)*2;
            pair[0] += m.source == i+1;
            pair[1] += m.day != 0;
        }
    }
}

int validate_news(const Resident *r, const News *news, uint32_t n,
                  uint32_t seed, uint32_t day, uint32_t mode, const Community *c, unsigned flags)
{
    return validate_news_at(r,news,n,seed,day,mode,c,flags,NULL);
}
