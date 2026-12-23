// Experimental population kernel. All state belongs to the caller.
// IDs are array indices. Independent draws keep paired histories comparable.
#include <stdint.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

enum { LINKS = 4, TRAITS = 16, PAYDAY = 7, SETTLEMENT = PAYDAY + 3 };
typedef struct {
    uint32_t household, workplace, wage, earned, paid, spent, balance, short_days;
    uint32_t contact[LINKS];
    uint32_t heard, source; // Day and one-based informant. Self means witnessed.
#ifdef WIDE
    uint32_t traits[TRAITS];
#else
    uint32_t traits[2];
#endif
} Resident;

_Static_assert(sizeof(Resident) == 4 * (14 +
#ifdef WIDE
    16
#else
    2
#endif
    ), "unexpected padding");

size_t resident_size(void) { return sizeof(Resident); }

static uint32_t draw(uint32_t seed, uint32_t id, uint32_t stream)
{
    uint32_t x = seed + id * 0x9e3779b9u + stream * 0x85ebca6bu;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

static unsigned trait(const Resident *p, unsigned index)
{
#ifdef WIDE
    return p->traits[index];
#else
    return (p->traits[index / 8] >> (4 * (index % 8))) & 15u;
#endif
}

void populate(Resident *r, uint32_t n, uint32_t seed)
{
    memset(r, 0, n * sizeof(*r));
    for (uint32_t i = 0; i < n; ++i) {
        Resident *p = &r[i];
        p->household = i / 4;
        p->workplace = draw(seed, i, 1) % (n / 20 + 2);
        if (i == 0) p->workplace = 0; // Always have a witness and a housemate.
        if (i == 1) p->workplace = 1;
        p->wage = 8 + draw(seed, i, 2) % 7;
        p->balance = 56 + draw(seed, i, 3) % 24;
        // One household member if possible, then distinct acquaintances.
        uint32_t first = i / 4 * 4;
        p->contact[0] = i + 1 < n && i % 4 != 3 ? i + 1 : first;
        if (p->contact[0] == i) p->contact[0] = 0;
        for (unsigned j = 1; j < LINKS; ++j) {
            uint32_t candidate = draw(seed, i, 4 + j) % n;
            for (;;) {
                unsigned k = 0;
                while (k < j && p->contact[k] != candidate) ++k;
                if (candidate != i && k == j) break;
                candidate = (candidate + 1) % n;
            }
            p->contact[j] = candidate;
        }
        for (unsigned j = 0; j < TRAITS; ++j) {
            unsigned value = draw(seed, i, 10 + j) & 15u;
#ifdef WIDE
            p->traits[j] = value;
#else
            p->traits[j / 8] |= value << (4 * (j % 8));
#endif
        }
    }
}

// E3 keeps the four-link budget. Blocks and associations stand in for
// eventual street geography and membership records.
enum { LOCAL = 1, RELEVANCE = 2, DECAY = 4, RENEW = 8, BLOCK = 128 };
static uint32_t association(uint32_t i, uint32_t n, uint32_t seed)
{
    return draw(seed, i, 40) % (n / 20 + 2);
}

static int available(const Resident *r, uint32_t i, unsigned slot, uint32_t candidate)
{
    if (candidate == i) return 0;
    for (unsigned j = 0; j < slot; ++j)
        if (r[i].contact[j] == candidate) return 0;
    return 1;
}

int localize(Resident *r, uint32_t n, uint32_t seed)
{
    uint32_t groups = n / 20 + 2;
    uint32_t *head = malloc((groups + n) * sizeof(*head));
    if (!head) return 0;
    uint32_t *next = head + groups;
    for (unsigned slot = 1; slot < LINKS; ++slot) {
        if (slot > 1) {
            // Circular membership lists. Each lookup skips at most the
            // speaker and the links already selected.
            for (uint32_t j = 0; j < groups; ++j) head[j] = n;
            for (uint32_t i = 0; i < n; ++i) {
                uint32_t g = slot == 2 ? r[i].workplace : association(i, n, seed);
                if (head[g] == n) {
                    head[g] = i;
                    next[i] = i;
                } else {
                    next[i] = next[head[g]];
                    next[head[g]] = i;
                }
            }
        }
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t candidate = i;
            if (slot == 1) {
                uint32_t start = i / BLOCK * BLOCK;
                uint32_t size = n - start < BLOCK ? n - start : BLOCK;
                uint32_t offset = draw(seed, i, 41) % size;
                for (uint32_t j = 0; j < size; ++j) {
                    uint32_t v = start + (offset + j) % size;
                    if (r[v].household != r[i].household) {
                        candidate = v;
                        break;
                    }
                }
            } else {
                candidate = next[i];
                while (candidate != i && !available(r, i, slot, candidate))
                    candidate = next[candidate];
            }
            // Sparse groups and partial blocks can lack a distinct peer.
            if (candidate == i) candidate = draw(seed, i, 41 + slot) % n;
            while (!available(r, i, slot, candidate)) candidate = (candidate + 1) % n;
            r[i].contact[slot] = candidate;
        }
    }
    free(head);
    return 1;
}

// Sparse history is output only. A day has at most n each of payroll,
// transfers, shortfalls and first reports. Each transfer exhausts a donor's
// surplus or satisfies a recipient, so even a partial household fits.
enum { MISSED = 1, SETTLED, HELP, SHORT, REPORT };
typedef struct {
    uint32_t *words;
    uint32_t count;
} Journal;

static void emit(Journal *log, uint32_t kind, uint32_t day,
                 uint32_t actor, uint32_t other, uint32_t amount)
{
    if (!log->words) return;
    uint32_t *record = log->words + 4 * log->count++;
    record[0] = (day << 8) | kind;
    record[1] = actor;
    record[2] = other;
    record[3] = amount;
}

// Reserve eight units per donor for essentials. Rotate priority daily.
// Only cash needed for today's essentials is shared, without a debt.
static void pool(Resident *r, const uint32_t *members, uint32_t first, uint32_t end, uint32_t day, Journal *log)
{
    uint32_t size = end - first;
    for (uint32_t k = 0; k < size; ++k) {
        uint32_t i = first + (day + k) % size;
        if (members) i = members[i];
        if (r[i].balance >= 8) continue;
        for (uint32_t pos = first; pos < end && r[i].balance < 8; ++pos) {
            uint32_t j = members ? members[pos] : pos;
            if (r[j].balance <= 8) continue;
            uint32_t amount = r[j].balance - 8;
            if (amount > 8 - r[i].balance) amount = 8 - r[i].balance;
            r[j].balance -= amount;
            r[i].balance += amount;
            emit(log, HELP, day, i, j, amount);
        }
    }
}

// The first "affected" workplace IDs share one payroll disruption.
// Optional E7b state. Work chosen tonight displaces tomorrow's paid shift.
typedef struct {
    uint32_t receipts, missed, deducted;
    uint8_t away, pending, delayed, stress;
} Account;

// Optional index ordered by (household, resident ID). Strict order over
// n in-range IDs proves completeness without allocating a second index.
static int valid_members(const Resident *r, uint32_t n, const uint32_t *members)
{
    if (!members || !n) return 0;
    for (uint32_t k=0; k<n; ++k) {
        uint32_t i=members[k];
        if (i>=n) return 0;
        if (k) {
            uint32_t j=members[k-1];
            if (r[j].household>r[i].household ||
                (r[j].household==r[i].household && j>=i)) return 0;
        }
    }
    return 1;
}

static void settle_day(Resident *r, uint32_t n, uint32_t day, uint32_t affected,
             uint32_t pooled, Journal *log, Account *accounts, const uint32_t *members)
{
    for (uint32_t first=0, end; first<n; first=end) {
        if (members) {
            end=first+1;
            while (end<n && r[members[end]].household==r[members[first]].household) ++end;
        } else end = first + 4 < n ? first + 4 : n;
        int needs_help = 0;
        for (uint32_t pos = first; pos < end; ++pos) {
            uint32_t i = members ? members[pos] : pos;
            Resident *p = &r[i];
            Account *a = accounts ? accounts+i : NULL;
            if (a && a->away) {
                ++a->missed;
                ++a->pending;
                a->away = 0;
            } else p->earned += p->wage;
            uint32_t payment = day % PAYDAY == 0 ? PAYDAY * p->wage : 0;
            if (a && payment) {
                payment -= a->pending*p->wage;
                if (day==PAYDAY && p->workplace<affected) a->delayed = a->pending;
                else a->deducted += a->pending;
                a->pending = 0;
            }
            if (p->workplace < affected) {
                if (day == PAYDAY) {
                    emit(log, MISSED, day, i, p->workplace, payment);
                    payment = 0;
                    p->heard = day;
                    p->source = i + 1;
                }
                if (day == SETTLEMENT) {
                    payment = PAYDAY * p->wage;
                    if (a) {
                        payment -= a->delayed*p->wage;
                        a->deducted += a->delayed;
                        a->delayed = 0;
                    }
                    emit(log, SETTLED, day, i, p->workplace, payment);
                }
            }
            p->paid += payment;
            p->balance += payment;
            needs_help |= p->balance < 8;
        }
        if (pooled && needs_help) pool(r, members, first, end, day, log);
        for (uint32_t pos = first; pos < end; ++pos) {
            uint32_t i = members ? members[pos] : pos;
            Resident *p = &r[i];
            uint32_t cost = 8 + (trait(p, 0) < 6 && p->balance >= 20 ? 2 : 0);
            if (p->balance < cost) {
                if (accounts) accounts[i].stress = PAYDAY;
                ++p->short_days;
                emit(log, SHORT, day, i, p->household, cost - p->balance);
                cost = p->balance;
            }
            p->spent += cost;
            p->balance -= cost;
        }
    }
}

void economy(Resident *r, uint32_t n, uint32_t day, uint32_t affected,
             uint32_t pooled, Journal *log)
{
    settle_day(r,n,day,affected,pooled,log,NULL,NULL);
}

#include "news.inc"

// Validate all external indices before advancing a restored population.
static int check_accounts(const Resident *r, uint32_t n, uint32_t day, uint32_t seed,
             uint32_t affected, uint32_t pooled, const Account *accounts, const uint32_t *history, const uint32_t *members,
             const int32_t *external)
{
    int64_t delta = 0;
    for (uint32_t pos=0; pos<n; ++pos) {
        uint32_t i=members ? members[pos] : pos;
        const Resident *p = &r[i];
        const Account zero = {0};
        const Account *a = accounts ? accounts+i : &zero;
        if (a->missed>day || a->pending>day%PAYDAY ||
            a->missed!=a->deducted+a->pending+a->delayed) return 0;
        if ((!members && p->household != i / 4) || p->workplace >= n / 20 + 2 ||
            p->wage < 8 || p->wage > 14 || p->earned != (day-a->missed) * p->wage ||
            p->short_days > day)
            return 0;
        int witness = day >= PAYDAY && p->workplace < affected;
        uint32_t weeks = day / PAYDAY - (witness && day < SETTLEMENT);
        if (a->deducted>weeks*PAYDAY || p->paid != (weeks*PAYDAY-a->deducted)*p->wage ||
            witness != (p->source == i + 1)) return 0;
        delta += (int64_t)p->balance + p->spent - (56 + draw(seed, i, 3) % 24 + p->paid + a->receipts);
        if (external) delta -= external[i];
        int last=pos+1==n || (members ? p->household!=r[members[pos+1]].household : i%4==3);
        if ((!pooled || last) && delta != 0) return 0;
        for (unsigned j = 0; j < LINKS; ++j)
            if (p->contact[j] >= n || !available(r, i, j, p->contact[j])) return 0;
        if (p->heard) {
            if (!affected || p->heard < PAYDAY || p->heard > day ||
                !p->source || p->source > n) return 0;
            if (p->source == i + 1) {
                if (p->workplace >= affected || p->heard != PAYDAY) return 0;
            } else {
                const Resident *s = &r[p->source - 1];
                if (!s->heard || s->heard >= p->heard) return 0;
                if (!linked_at(r,n,p->source-1,i,p->heard,history)) return 0;
            }
        } else if (p->source) return 0;
    }
    return 1;
}

int validate_accounts_at(const Resident *r, uint32_t n, uint32_t day, uint32_t seed,
             uint32_t affected, uint32_t pooled, const Account *accounts, const uint32_t *history)
{
    return check_accounts(r,n,day,seed,affected,pooled,accounts,history,NULL,NULL);
}

int household_day(Resident *r, Account *a, uint32_t n, uint32_t day, uint32_t affected,
                  unsigned pooled, const uint32_t *members)
{
    if (!valid_members(r,n,members)) return 0;
    Journal empty={0};
    settle_day(r,n,day,affected,pooled,&empty,a,members);
    return 1;
}

int household_validate(const Resident *r, uint32_t n, uint32_t day, uint32_t seed,
                       uint32_t affected, unsigned pooled, const Account *a,
                       const uint32_t *history, const uint32_t *members)
{
    return valid_members(r,n,members) &&
           check_accounts(r,n,day,seed,affected,pooled,a,history,members,NULL);
}

// Signed cumulative net cash crossings per resident, separate from provider fees.
// The caller reconciles the other side (visitor purse or external destination).
int household_validate_flow(const Resident *r, uint32_t n, uint32_t day, uint32_t seed,
                            uint32_t affected, unsigned pooled, const Account *a,
                            const uint32_t *history, const uint32_t *members, const int32_t *external)
{
    return external && valid_members(r,n,members) &&
           check_accounts(r,n,day,seed,affected,pooled,a,history,members,external);
}

int validate_accounts(const Resident *r, uint32_t n, uint32_t day, uint32_t seed,
             uint32_t affected, uint32_t pooled, const Account *accounts)
{
    return validate_accounts_at(r,n,day,seed,affected,pooled,accounts,NULL);
}

int validate(const Resident *r, uint32_t n, uint32_t day, uint32_t seed,
             uint32_t affected, uint32_t pooled)
{
    return validate_accounts(r,n,day,seed,affected,pooled,NULL);
}

void totals(const Resident *r, uint32_t n, uint64_t *out)
{
    memset(out, 0, 5 * sizeof(*out));
    uint32_t last = UINT32_MAX;
    for (uint32_t i = 0; i < n; ++i) {
        const Resident *p = &r[i];
        out[0] += p->earned - p->paid;
        out[1] += p->short_days;
        out[2] += p->heard != 0;
        out[3] += p->source == i + 1;
        if (p->short_days && p->household != last) {
            last = p->household;
            ++out[4];
        }
    }
}

// Diagnostic aggregates exclude witnesses from audience comparisons.
void audience(const Resident *r, uint32_t n, uint64_t *out)
{
    memset(out, 0, 9 * sizeof(*out));
    for (uint32_t i = 0; i < n; ++i) {
        const Resident *p = &r[i];
        if (p->source == i + 1) continue;
        unsigned bin = trait(p, 2) >= 8 ? 2 : 0;
        ++out[bin];
        if (!p->heard) continue;
        ++out[bin + 1];
        const Resident *s = &r[p->source - 1];
        for (unsigned j = 0; j < LINKS; ++j)
            if (s->contact[j] == i) ++out[4 + j];
        out[8] += (p->source - 1) / BLOCK != i / BLOCK;
    }
}

#include "preferences.inc"
#include "projects.inc"
#include "encounters.inc"
#include "compact.inc"
#include "village.inc"
