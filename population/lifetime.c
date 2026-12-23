// Reference replay workspace, not the proposed save format.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { YEAR=360, BLOCK=128, LIMIT=2048, MODES=7 };
typedef struct {
    uint64_t records, dormant, active, same, decisions, matches, missed,
             extra, no_meeting, unused, no_switch, early, early_no_meeting,
             early_unused, early_no_switch, switches, changed;
} Stats;

typedef struct {
    unsigned char score[LIMIT], known[LIMIT], seen_again[LIMIT], recalled[LIMIT], decisive[LIMIT];
    int active[LIMIT], count, best, promoted[LIMIT], dormant_since[LIMIT];
    int older[LIMIT], newer[LIMIT], head, tail, sleeping, records;
} State;

static void unlink_peer(State *s,int j)
{
    int a=s->older[j], b=s->newer[j];
    if (a<0) s->head=b; else s->newer[a]=b;
    if (b<0) s->tail=a; else s->older[b]=a;
    s->sleeping--;
}

static void forget(State *s)
{
    int j=s->head;
    unlink_peer(s,j);
    s->known[j]=0;
    s->records--;
}

static void sleep_peer(State *s,int j,int day)
{
    s->dormant_since[j]=day;
    s->older[j]=s->tail;
    s->newer[j]=-1;
    if (s->tail<0) s->head=j; else s->newer[s->tail]=j;
    s->tail=j;
    s->sleeping++;
}

static void move(State *s,int i,const uint16_t *loc)
{
    int keep=0,b=-1;
    for (int k=0;k<s->count;k++) {
        int j=s->active[k];
        if (!s->known[j] && loc[i]/BLOCK!=loc[j]/BLOCK) {
            s->score[j]=0;
            continue;
        }
        s->active[keep++]=j;
        if (b<0 || s->score[j]>s->score[b] || (s->score[j]==s->score[b] && j<b)) b=j;
    }
    s->count=keep;
    if (s->best>=0 && !s->score[s->best]) s->best=b;
}

static int step(State *s,int mode,int i,int day,int j,int banned)
{
    static const int caps[MODES]={LIMIT,0,LIMIT,LIMIT,8,32,64};
    int age=mode==2 ? YEAR : mode==3 ? 5*YEAR : 0;
    while (age && s->head>=0 && day-s->dormant_since[s->head]>=age) forget(s);
    if ((day+i)%60==0) {
        int keep=0;
        for (int k=0;k<s->count;k++) {
            int v=s->active[k];
            if (--s->score[v]) s->active[keep++]=v;
            else if (s->known[v]) sleep_peer(s,v,day);
        }
        s->count=keep;
        if (s->best>=0 && !s->score[s->best]) s->best=-1;
        while (s->sleeping>caps[mode]) forget(s);
    }
    if (j<0) return 0;
    int old=s->score[j], bonus=!old && s->known[j];
    if (s->known[j]) s->seen_again[j]=1;
    if (!old) s->active[s->count++]=j;
    if (bonus) {
        unlink_peer(s,j);
        s->recalled[j]=1;
    }
    int value=old==15 ? 15 : old+1+bonus;
    int rival=s->best<0 ? 0 : s->score[s->best];
    int decided=bonus && rival==2;
    if (decided) s->decisive[j]=1;
    s->score[j]=value;
    if (j!=banned && !s->known[j] && value>=3) {
        s->known[j]=1;
        s->promoted[j]=day;
        s->records++;
    }
    if (value>=rival) s->best=j;
    return decided;
}

// Events are day-major stable IDs. Every location change has a full
// resident-to-slot permutation. A negative encounter is encoded as -1.
int lifetime(int n,int years,const int16_t *events,int moves,const uint32_t *when,
             const uint16_t *loc,Stats *stats)
{
    if (n<1 || n>LIMIT || years<1 || years>100 || !events || !stats ||
        moves<1 || !when || !loc || when[0]!=1) return 0;
    int days=years*YEAR;
    for (int k=0;k<moves;k++) {
        if (when[k]>(unsigned)days || (k && when[k]<=when[k-1])) return 0;
        unsigned char used[LIMIT]={0};
        for (int i=0;i<n;i++) {
            unsigned slot=loc[k*n+i];
            if (slot>=(unsigned)n || used[slot]) return 0;
            used[slot]=1;
        }
    }
    memset(stats,0,sizeof(*stats)*years*MODES);
    State *s=malloc(MODES*sizeof(*s));
    if (!s) return 0;
    for (int i=0;i<n;i++) {
        memset(s,0,MODES*sizeof(*s));
        for (int m=0;m<MODES;m++) s[m].head=s[m].tail=s[m].best=-1;
        int k=0;
        for (int day=1;day<=days;day++) {
            if (k+1<moves && when[k+1]==(unsigned)day) {
                ++k;
                for (int m=0;m<MODES;m++) move(s+m,i,loc+k*n);
            }
            int j=events[(day-1)*n+i];
            if (j < -1 || j>=n || j==i || (j>=0 && loc[k*n+i]/BLOCK!=loc[k*n+j]/BLOCK)) {
                free(s); return 0;
            }
            int ref=0;
            Stats *row=stats+((day-1)/YEAR)*MODES;
            for (int m=0;m<MODES;m++) {
                State *a=s+m;
                int before=a->best;
                int won=step(a,m,i,day,j,-1);
                if (!m) ref=won;
                Stats *r=row+m;
                r->same+=a->best==s->best;
                r->decisions+=won;
                r->matches+=won && ref;
                r->missed+=ref && !won;
                r->extra+=won && !ref;
                r->switches+=a->best!=before;
                if (s->best!=a->best && j>=0) r->changed++;
                if (day%YEAR==0) {
                    r->records+=a->records;
                    r->dormant+=a->sleeping;
                    r->active+=a->count;
                }
            }
        }
        Stats *last=stats+(years-1)*MODES;
        for (int j=0;j<n;j++) if (s->known[j]) {
            last->no_meeting+=!s->seen_again[j];
            last->unused+=!s->recalled[j];
            last->no_switch+=!s->decisive[j];
            if (s->promoted[j]<=days/2) {
                last->early++;
                last->early_no_meeting+=!s->seen_again[j];
                last->early_unused+=!s->recalled[j];
                last->early_no_switch+=!s->decisive[j];
            }
        }
    }
    free(s);
    return 1;
}

// Suppress promotion for exactly one directed pair, keeping ordinary
// encounters and fading intact. Attendance never depends on routing.
int ablate(int n,int years,const int16_t *events,int moves,const uint32_t *when,
           const uint16_t *loc,int i,uint64_t *out)
{
    if (!n || n>LIMIT || i<0 || i>=n || years<1 || years>100 || !events ||
        !when || !loc || !out || moves<1 || when[0]!=1) return 0;
    int days=years*YEAR;
    int *trace=malloc(2*days*sizeof(*trace));
    State *s=malloc(2*sizeof(*s));
    if (!trace || !s) { free(trace); free(s); return 0; }
    memset(out,0,6*sizeof(*out));
    for (int d=0;d<days;d++) {
        int j=events[d*n+i];
        if (j < -1 || j>=n || j==i) { free(trace); free(s); return 0; }
        trace[d]=j;
    }
    for (int banned=-1;banned<n;banned++) {
        if (banned>=0 && !s[0].known[banned]) continue;
        State *a=s+(banned>=0);
        memset(a,0,sizeof(*a));
        a->head=a->tail=a->best=-1;
        int k=0,first=0;
        for (int day=1;day<=days;day++) {
            if (k+1<moves && when[k+1]==(unsigned)day) {
                ++k;
                move(a,i,loc+k*n);
            }
            step(a,0,i,day,trace[day-1],banned);
            if (banned<0) trace[days+day-1]=a->best;
            else if (a->best!=trace[days+day-1]) {
                first=day;
                break;
            }
        }
        if (banned>=0) {
            out[0]++;
            out[1]+=first==0;
            out[2]+=s->decisive[banned]!=0;
            out[3]+=s->promoted[banned]<=days/2;
            out[4]+=s->promoted[banned]<=days/2 && !first;
            out[5]+=first && first-s->promoted[banned]>5*YEAR;
        }
    }
    free(trace); free(s);
    return 1;
}
