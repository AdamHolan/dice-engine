// Isolated compression trial. Include the unchanged permanent reference.
#include "lifetime.c"

// Two-byte page number, population count, then up to 15 sorted offsets
// or a 128-bit bitmap. IDs are stable across household moves.
typedef struct { uint8_t *data; unsigned used,cap; } Archive;
static unsigned span(unsigned n) { return n ? 3+(n<16?n:16) : 0; }
static unsigned page(const uint8_t *p) { return p[0]+256u*p[1]; }
static unsigned seek(const Archive *a,unsigned key)
{
    unsigned at=0;
    while (at<a->used && page(a->data+at)<key) at+=span(a->data[at+2]);
    return at;
}

static int has(const uint8_t *p,unsigned bit)
{
    if (p[2]>=16) return !!(p[3+bit/8]&(1u<<(bit%8)));
    for (unsigned k=0;k<p[2];k++) if (p[3+k]==bit) return 1;
    return 0;
}

static int contains(const Archive *a,unsigned id)
{
    unsigned at=seek(a,id/128);
    return at<a->used && page(a->data+at)==id/128 && has(a->data+at,id%128);
}

// Insert (add=1) or consume a remembered identity. Zero means no change.
static int edit(Archive *a,unsigned id,int add)
{
    unsigned key=id/128,bit=id%128,at=seek(a,key),n=0;
    uint8_t buf[19]={0};
    if (at<a->used && page(a->data+at)==key) {
        n=a->data[at+2];
        memcpy(buf,a->data+at,span(n));
    }
    if (has(buf,bit)==add) return 0;
    unsigned next=add?n+1:n-1;
    if (n>=16 || next>=16) {
        uint8_t bitmap[16]={0};
        if (n>=16) memcpy(bitmap,buf+3,16);
        else for (unsigned k=0;k<n;k++) {
            unsigned b=buf[3+k];
            bitmap[b/8]|=1u<<(b%8);
        }
        bitmap[bit/8]^=1u<<(bit%8);
        if (next>=16) memcpy(buf+3,bitmap,16);
        else for (unsigned b=0,k=0;b<128;b++)
            if (bitmap[b/8]&(1u<<(b%8))) buf[3+k++]=b;
    } else {
        unsigned k=0;
        while (k<n && buf[3+k]<bit) k++;
        if (add) {
            memmove(buf+4+k,buf+3+k,n-k);
            buf[3+k]=bit;
        } else memmove(buf+3+k,buf+4+k,n-k-1);
    }
    unsigned bytes=a->used-span(n)+span(next);
    if (bytes>a->cap) {
        unsigned capacity=(bytes+15u)&~15u;
        uint8_t *tmp=realloc(a->data,capacity);
        if (!tmp) return -1;
        a->data=tmp;
        a->cap=capacity;
    }
    buf[0]=(uint8_t)key; buf[1]=(uint8_t)(key>>8); buf[2]=(uint8_t)next;
    memmove(a->data+at+span(next),a->data+at+span(n),a->used-at-span(n));
    memcpy(a->data+at,buf,span(next));
    a->used=bytes;
    return 1;
}

static int valid(const Archive *a)
{
    unsigned prev=0;
    for (unsigned at=0;at<a->used;) {
        if (a->used-at<3) return 0;
        const uint8_t *p=a->data+at;
        unsigned n=p[2];
        if (!n || n>128 || span(n)>a->used-at || page(p)>=8192 ||
            (at && page(p)<=prev)) return 0;
        if (n<16) {
            for (unsigned k=0;k<n;k++)
                if (p[3+k]>=128 || (k && p[3+k]<=p[2+k])) return 0;
        } else {
            unsigned count=0;
            for (unsigned b=0;b<128;b++) count+=has(p,b);
            if (count!=n) return 0;
        }
        prev=page(p);
        at+=span(n);
    }
    return 1;
}

// Positive scores only. Iterate the sparse active list on moves and fades.
typedef struct { int id; unsigned char score,lasting; } Live;
typedef struct { Live row[LIMIT]; int count,best; Archive archive; } Trial;
typedef struct {
    uint64_t bytes,capacity,records,dormant,lookups,hits,decisions,flat,delta;
} Sample;

static int update(Trial *t,int i,int j,int day,const uint16_t *moved,
                  const uint32_t *keys,Sample *s)
{
    if (moved || (day+i)%60==0) {
        int keep=0,best=-1,replacement=-1;
        for (int k=0;k<t->count;k++) {
            Live v=t->row[k];
            if (moved && !v.lasting && moved[i]/BLOCK!=moved[v.id]/BLOCK) continue;
            if ((day+i)%60==0 && !--v.score) {
                if (v.lasting && edit(&t->archive,keys[v.id],1)!=1) return -1;
                continue;
            }
            if (t->best==k) best=keep;
            t->row[keep]=v;
            if (replacement<0 || v.score>t->row[replacement].score ||
                (v.score==t->row[replacement].score && v.id<t->row[replacement].id)) replacement=keep;
            keep++;
        }
        t->count=keep;
        t->best=best<0 ? replacement : best;
    }
    if (j<0) return 0;
    int k=0;
    while (k<t->count && t->row[k].id!=j) k++;
    int bonus=0;
    if (k==t->count) {
        s->lookups++;
        bonus=edit(&t->archive,keys[j],0);
        if (bonus<0) return -1;
        s->hits+=bonus;
        t->row[k]=(Live){j,0,(unsigned char)bonus};
        t->count++;
    }
    Live *v=t->row+k;
    int rival=t->best<0?0:t->row[t->best].score;
    if (v->score<15) v->score+=1+bonus;
    if (v->score>=3) v->lasting=1;
    if (v->score>=rival) t->best=k;
    s->decisions+=bonus && rival==2;
    return bonus && rival==2;
}

// Compare every year's decoded IDs, scores and promotion status. Also
// export year-end dormant keys for independent codec and timing comparisons.
static int checkpoint(Trial *t,State *ref,const uint32_t *keys,int n,Sample *s,
                      uint8_t *dest,uint32_t *offset)
{
    Archive *a=&t->archive;
    if (!valid(a) || ref->count!=t->count) return 0;
    unsigned count=0;
    for (unsigned at=0;at<a->used;at+=span(a->data[at+2])) count+=a->data[at+2];
    if ((int)count!=ref->sleeping) return 0;
    for (int i=0;i<n;i++)
        if (ref->known[i] && !ref->score[i] && !contains(a,keys[i])) return 0;
    for (int k=0;k<t->count;k++) {
        Live v=t->row[k];
        if (ref->score[v.id]!=v.score || ref->known[v.id]!=v.lasting) return 0;
    }
    s->bytes+=a->used;
    s->capacity+=a->cap;
    s->records+=ref->records;
    s->dormant+=count;
    s->flat+=(count*20+7)/8;
    unsigned last=0;
    for (unsigned at=0;at<a->used;at+=span(a->data[at+2])) {
        const uint8_t *p=a->data+at;
        for (unsigned b=0;b<128;b++) if (has(p,b)) {
            unsigned id=page(p)*128+b,gap=id-last;
            s->delta+=1+(gap>=128)+(gap>=16384);
            last=id;
        }
    }
    if (dest) {
        if (a->used) memcpy(dest+offset[0],a->data,a->used);
        offset[1]=offset[0]+a->used;
    }
    return 1;
}

int archive_trial(int n,int years,const int16_t *events,int moves,const uint32_t *when,
                  const uint16_t *loc,const uint32_t *keys,Sample *stats,
                  uint8_t *dest,uint32_t *offset)
{
    if (n<1 || n>LIMIT || years<1 || years>100 || moves<1 || !events || !when ||
        !loc || !keys || !stats || !dest || !offset || when[0]!=1) return 0;
    for (int i=0;i<n;i++) {
        if (keys[i]>=1u<<20) return 0;
        for (int j=0;j<i;j++) if (keys[j]==keys[i]) return 0;
    }
    for (int k=0;k<moves;k++) {
        if ((k && when[k]<=when[k-1]) || when[k]>(unsigned)years*YEAR) return 0;
        unsigned char used[LIMIT]={0};
        for (int i=0;i<n;i++) {
            unsigned slot=loc[k*n+i];
            if (slot>=(unsigned)n || used[slot]) return 0;
            used[slot]=1;
        }
    }
    memset(stats,0,sizeof(*stats)*years);
    offset[0]=0;
    for (int i=0;i<n;i++) {
        State ref={.best=-1,.head=-1,.tail=-1};
        Trial t={.best=-1};
        int k=0,ok=1;
        for (int day=1;day<=years*YEAR;day++) {
            const uint16_t *moved=NULL;
            if (k+1<moves && when[k+1]==(unsigned)day) {
                moved=loc+(++k)*n;
                move(&ref,i,moved);
            }
            int j=events[(day-1)*n+i];
            Sample *s=stats+(day-1)/YEAR;
            if (j < -1 || j>=n || j==i || (j>=0 && loc[k*n+i]/BLOCK!=loc[k*n+j]/BLOCK) ||
                step(&ref,0,i,day,j,-1)!=update(&t,i,j,day,moved,keys,s) ||
                ref.best!=(t.best<0?-1:t.row[t.best].id) ||
                (!(day%YEAR) && !checkpoint(&t,&ref,keys,n,s,day==years*YEAR?dest:NULL,offset+i))) {
                ok=0;
                break;
            }
        }
        free(t.archive.data);
        if (!ok) return -i-1;
    }
    return 1;
}

// Timed reads over validated in-memory rows. The flat control uses
// three little-endian bytes per sorted identity.
uint64_t archive_reads(int flat,uint8_t *data,const uint32_t *off,
                       const uint32_t *queries,unsigned count)
{
    uint64_t sum=0;
    for (unsigned k=0;k<count;k++) {
        unsigned i=queries[2*k],id=queries[2*k+1];
        Archive a={data+off[i],off[i+1]-off[i],0};
        if (!flat) {
            sum+=contains(&a,id);
            continue;
        }
        unsigned lo=0,hi=a.used/3;
        while (lo<hi) {
            unsigned mid=(lo+hi)/2;
            uint8_t *p=a.data+mid*3;
            unsigned v=p[0]+256u*p[1]+65536u*p[2];
            if (v==id) { sum++; break; }
            if (v<id) lo=mid+1;
            else hi=mid;
        }
    }
    return sum;
}
