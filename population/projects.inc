// E6c. One project at a time. Fixed five-slot menu throughout a trial.
typedef struct {
    Needs needs;
    uint8_t inertia, progress, stock[3];
} Worker;
typedef struct {
    Opportunity option;
    uint8_t days, price[3], held, extend, anticipate;
} Project;
_Static_assert(sizeof(Worker)==10 && sizeof(Project)==20, "project layout");
enum { DAILY_ONLY, FORECAST, SCARCITY };
enum { RESTED, CHANGED, UNMET, STARTED, FINISHED, FORCED, QUIT, LOST, ACTIVE, METRICS };
static const int refill[] = {3,3,1};

void workers_start(Worker *w, uint32_t n, uint32_t seed)
{
    for (uint32_t i=0; i<n; ++i) {
        w[i] = (Worker){0};
        for (unsigned k=0; k<DRIVES; ++k)
            w[i].needs.satisfaction[k] = draw(seed,i,800000+k)&15u;
        for (unsigned k=0; k<3; ++k)
            w[i].stock[k] = draw(seed,i,820000+k)&15u;
    }
}

// With constant prices and replenishment, the tightest budget is on
// either the first or the final payment. Price scarcity by that margin.
static int budget(const Worker *w, const Project *a, int days, int policy, int ledger)
{
    int penalty = 0;
    for (unsigned k=0; k<3; ++k) {
        int price = a->price[k], margin = w->stock[k]-price;
        int income = ledger && k==2 ? 0 : refill[k];
        if (policy >= FORECAST && price > income)
            margin -= (days-1)*(price-income);
        if (margin < 0) return -1;
        if (policy == SCARCITY)
            penalty += 10000*price/(2+margin);
    }
    return penalty;
}

// E8c one-rule comparisons. Defaults preserve the original project policy.
enum { NO_FIT=64, NO_INERTIA=128, NO_FORECAST=256, NO_GAPS=512,
       NO_ANTICIPATION=1024, NO_DELAY=2048, CLOSE_SUPPER=32 };

// Optional C1 destinations, row-major by resident then menu slot.
// Travel utility uses basis points, provider is a resident index.
typedef struct { uint32_t cost, provider, venue; } Visit;
_Static_assert(sizeof(Visit)==12,"visit layout");

static void decide_projects(const Resident *r, Worker *workers, uint32_t n, uint32_t seed,
                 const Project *menu, int policy, int bill, uint64_t *stats, int ledger, const Account *stress, unsigned flags, const Visit *visits)
{
    unsigned scoring = flags & NO_FIT ? GAP : FIT;
    const Needs empty = {0};
    memset(stats,0,METRICS*sizeof(*stats));
    for (uint32_t i=0; i<n; ++i) {
        Worker *w = workers+i;
        Needs *s = &w->needs;
        for (unsigned k=0; k<DRIVES; ++k)
            if (s->satisfaction[k]) --s->satisfaction[k];
        for (unsigned k=0; k<3; ++k) {
            int v = w->stock[k]+(ledger && k==2 ? 0 : refill[k]);
            w->stock[k] = v>15 ? 15 : v;
        }
        w->stock[2] = w->stock[2]>bill ? w->stock[2]-bill : 0;
        unsigned selected = 0;
        int best = 0, blocked = 0;
        for (unsigned j=0; j<5; ++j) {
            // E8a paired intervention. Same seeded cohort in every model.
            if ((flags & CLOSE_SUPPER) && j==3 && draw(seed,i,860000)%4==0) continue;
            const Project *a = menu+j;
            int same = s->last == j+1;
            int done = same ? w->progress : 0;
            int left = a->days-done;
            int cost = budget(w,a,left,policy,ledger);
            if (cost < 0) {
                if (done) blocked = 1;
                continue;
            }
            // Estimate average daily return at current needs. Only the
            // primary reward can partially move to the final day.
            const Needs *view = flags & NO_GAPS ? &empty : s;
            int score = preference_score(r+i,view,&a->option,scoring)-cost;
            if (visits) score += 10000*a->option.cost - (int)visits[5*i+j].cost;
            // E6d optionally retain the smallest bonus through unfinished work.
            if (stress) score -= 10000*stress[i].stress*a->price[2];
            if (same && !(flags & NO_INERTIA)) score += 30000*(done && a->extend && !w->inertia ? 1 : w->inertia);
            if (done && a->anticipate && !(flags & (NO_ANTICIPATION|NO_DELAY))) {
                Opportunity bank = a->option;
                bank.cost = 0;
                for (unsigned k=0; k<DRIVES; ++k)
                    bank.reward[k] = a->option.reward[k]==4 ? done*a->held : 0;
                score += preference_score(r+i,view,&bank,scoring)/left;
            }
            if (score > best || (score == best && score > 0 &&
                draw(seed,i,810001+j)>draw(seed,i,810000+selected))) {
                best = score;
                selected = j+1;
            }
        }
        if (selected != s->last) {
            ++stats[CHANGED];
            if (w->progress) {
                ++stats[blocked ? FORCED : QUIT];
                stats[LOST] += w->progress;
                w->progress = 0;
            }
        }
        w->inertia = !selected ? 0 :
            selected==s->last && w->inertia ? w->inertia-1 : 2;
        s->last = selected;
        if (!selected) ++stats[RESTED];
        else {
            const Project *a = menu+selected-1;
            for (unsigned k=0; k<3; ++k) w->stock[k] -= a->price[k];
            if (a->days>1 && !w->progress) ++stats[STARTED];
            int finished = ++w->progress == a->days;
            for (unsigned k=0; k<DRIVES; ++k) {
                int reward = a->option.reward[k];
                if (reward==4 && !(flags & NO_DELAY)) reward += a->held*((finished ? a->days : 0)-1);
                int v = s->satisfaction[k]+reward;
                s->satisfaction[k] = v>15 ? 15 : v;
            }
            if (finished) {
                if (a->days>1) ++stats[FINISHED];
                w->progress = 0;
            }
        }
        stats[ACTIVE] += w->progress>0;
        for (unsigned k=0; k<DRIVES; ++k) stats[UNMET] += gap(r+i,s,k,1);
    }
}

void project_day(const Resident *r, Worker *workers, uint32_t n, uint32_t seed,
                 const Project *menu, int policy, int bill, uint64_t *stats)
{
    decide_projects(r,workers,n,seed,menu,policy,bill,stats,0,NULL,0,NULL);
}

// E7. Call once after today's economy and communication. Existing balances
// fund projects directly. The worker cash byte caches spendable cash only.
// Modes 1..3: unrestricted, protect essentials, also react to payroll news.
void ledger_projects(Resident *r, Worker *workers, uint32_t n, uint32_t seed,
                     const Project *menu, unsigned day, unsigned mode, uint64_t *stats)
{
    uint64_t warned = 0, paid = 0;
    for (uint32_t i=0; i<n; ++i) {
        unsigned reserve = mode>=2 ? 8*(PAYDAY-1-day%PAYDAY) : 0;
        if (mode==3 && r[i].heard && day<SETTLEMENT) {
            reserve += 8*(SETTLEMENT-day);
            ++warned;
        }
        unsigned free_cash = r[i].balance>reserve ? r[i].balance-reserve : 0;
        workers[i].stock[2] = free_cash>15 ? 15 : free_cash;
    }
    decide_projects(r,workers,n,seed,menu,FORECAST,0,stats,1,NULL,0,NULL);
    for (uint32_t i=0; i<n; ++i) {
        unsigned action = workers[i].needs.last;
        if (!action) continue;
        unsigned price = menu[action-1].price[2];
        r[i].balance -= price;
        r[i].spent += price;
        paid += price;
    }
    stats[METRICS] = paid;
    stats[METRICS+1] = warned;
}

// E7b. Disposable sidecar only. Never mix account days and legacy days.
_Static_assert(sizeof(Account)==16,"account layout");
enum { EXACT_COST=1, RECYCLE=2, TIME_COST=4, SECURITY=8, HEED_NEWS=16 };

void account_day(Resident *r, Account *a, uint32_t n, uint32_t day, uint32_t affected, unsigned pooled)
{
    Journal empty = {0};
    settle_day(r,n,day,affected,pooled,&empty,a,NULL);
}

// Work backwards from the next payday. Above 19 some residents spend ten.
// No prediction of household transfers, future activity or future income.
static unsigned living_reserve(const Resident *p, unsigned days, unsigned flags)
{
    unsigned cash = 8*days;
    if ((flags & EXACT_COST) && trait(p,0)<6 && days>2) cash += 2*(days-2);
    return cash;
}

void account_projects(Resident *r, Worker *w, Account *a, uint32_t n, uint32_t seed,
                      const Project *menu, unsigned day, unsigned affected,
                      unsigned flags, unsigned lead, uint64_t *stats, const Visit *visits)
{
    uint64_t notices=0, fees=0, shifts=0, distressed=0, threatened=0;
    for (uint32_t i=0; i<n; ++i) {
        unsigned days = PAYDAY-1-day%PAYDAY;
        // Direct private employer notice. Keep social news on its original clock.
        if (day<PAYDAY && day+lead>=PAYDAY && r[i].workplace<affected) {
            days = SETTLEMENT-day-1;
            ++notices;
        }
        if ((flags & HEED_NEWS) && day<SETTLEMENT && r[i].heard) days += SETTLEMENT-day;
        unsigned reserve = living_reserve(r+i,days,flags);
        unsigned cash = r[i].balance>reserve ? r[i].balance-reserve : 0;
        w[i].stock[2] = cash>15 ? 15 : cash;
        distressed += a[i].stress>0;
        threatened += a[i].stress==PAYDAY;
    }
    decide_projects(r,w,n,seed,menu,(flags & NO_FORECAST)?DAILY_ONLY:FORECAST,
                    0,stats,1,(flags & SECURITY)?a:NULL,flags,visits);
    // All decisions are fixed before any payment. Each customer uses a
    // stable seeded provider per service, always a different resident.
    for (uint32_t i=0; i<n; ++i) {
        if (a[i].stress) --a[i].stress;
        unsigned action = w[i].needs.last;
        if (!action) continue;
        unsigned price = menu[action-1].price[2];
        r[i].balance -= price;
        r[i].spent += price;
        fees += price;
        if ((flags & RECYCLE) && price) {
            unsigned j = visits ? visits[5*i+action-1].provider : (i+1+draw(seed,i,830000+action)%(n-1))%n;
            r[j].balance += price;
            a[j].receipts += price;
        }
        if (action==2 && (flags & TIME_COST)) {
            a[i].away = 1;
            ++shifts;
        }
    }
    stats[METRICS] = fees;
    stats[METRICS+1] = notices;
    stats[METRICS+2] = shifts;
    stats[METRICS+3] = distressed;
    stats[METRICS+4] = threatened;
}
