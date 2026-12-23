// Disposable experiment. Base-four counters with inline carries and a
// per-block spill table. No changes to the population kernel.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { LIMIT=128, SPILL=255 };
typedef struct {
    uint8_t *extra;
    unsigned used,capacity,width;
} Pool;

static unsigned get(const uint8_t *row,unsigned j)
{
    return (row[j/4]>>(2*(j%4)))&3u;
}
static void put(uint8_t *row,unsigned j,unsigned value)
{
    unsigned shift=2*(j%4);
    row[j/4]=(row[j/4]&~(3u<<shift)) | (value<<shift);
}

// Each inline byte is a one-based peer ID worth four encounters.
// On overflow keep high digits for every peer. Promotion is permanent.
static unsigned upper(const Pool *p,const uint8_t *tag,unsigned slots,unsigned j)
{
    if (tag[0]==SPILL) return get(p->extra+p->width*tag[1],j);
    unsigned count=0;
    for (unsigned k=0;k<slots && tag[k];++k) count+=tag[k]==j+1;
    return count;
}

static int carry(Pool *p,uint8_t *tag,unsigned slots,unsigned j,unsigned hi)
{
    if (tag[0]!=SPILL) {
        for (unsigned k=0;k<slots;++k)
            if (!tag[k]) {tag[k]=j+1; return 1;}
        if (p->used==p->capacity) {
            unsigned cap=p->capacity+4;
            uint8_t *tmp=realloc(p->extra,p->width*cap);
            if (!tmp) return 0;
            p->extra=tmp;
            p->capacity=cap;
        }
        uint8_t *row=p->extra+p->width*p->used;
        memset(row,0,p->width);
        for (unsigned k=0;k<slots;++k) {
            unsigned u=tag[k]-1;
            put(row,u,get(row,u)+1);
        }
        tag[0]=SPILL;
        tag[1]=p->used++;
    }
    put(p->extra+p->width*tag[1],j,hi+1);
    return 1;
}

static void fade(Pool *p,uint8_t *row,unsigned slots)
{
    uint8_t *tag=row+p->width;
    for (unsigned j=0;j<p->width*4;++j) {
        unsigned low=get(row,j);
        if (low) put(row,j,low-1);
        else if (tag[0]==SPILL) {
            uint8_t *high=p->extra+p->width*tag[1];
            unsigned hi=get(high,j);
            if (hi) {put(high,j,hi-1);put(row,j,3);}
        } else {
            for (unsigned k=0;k<slots && tag[k];++k)
                if (tag[k]==j+1) {
                    memmove(tag+k,tag+k+1,slots-k-1);
                    tag[slots-1]=0;
                    put(row,j,3);
                    break;
                }
        }
    }
}

// Policy zero accumulates, one fades every 60 days. stats holds requested
// bytes at peak, spill count and distinct nonzero counters at the end.
int audit_replay(unsigned n,unsigned days,unsigned policy,unsigned slots,
                 const uint8_t *trace,uint8_t *out,uint8_t *final,unsigned *stats)
{
    if (!n || n>LIMIT || !days || days>255 || policy>1 || slots<2 || slots>32 ||
        !trace || !out || !stats) return 0;
    Pool p={.width=(n+3)/4};
    unsigned stride=p.width+slots;
    uint8_t *rows=calloc(n,stride);
    if (!rows) return 0;
    for (unsigned day=1;day<=days;++day) {
        for (unsigned i=0;i<n;++i) {
            uint8_t *r=rows+i*stride,*tag=r+p.width;
            unsigned k=(day-1)*n+i,peer=trace[k],best=day==1?0:out[k-n];
            if (peer>n || peer==i+1) goto fail;
            if (policy && (day+i)%60==0) {
                fade(&p,r,slots);
                if (best && !get(r,best-1) && !upper(&p,tag,slots,best-1)) best=0;
            }
            if (peer) {
                unsigned j=peer-1,lo=get(r,j),hi=upper(&p,tag,slots,j);
                unsigned value=lo+4*hi;
                if (value<15) {
                    if (lo==3 && !carry(&p,tag,slots,j,hi)) goto fail;
                    put(r,j,(lo+1)&3);
                    ++value;
                }
                if (!best || value>=get(r,best-1)+4*upper(&p,tag,slots,best-1)) best=peer;
            }
            out[k]=best;
        }
    }
    stats[0]=sizeof(p)+n*stride+p.capacity*p.width;
    stats[1]=p.used;
    stats[2]=0;
    if (final)
        for (unsigned i=0;i<n;++i) {
            uint8_t *r=rows+i*stride;
            for (unsigned j=0;j<n;++j) {
                unsigned v=get(r,j)+4*upper(&p,r+p.width,slots,j);
                final[i*n+j]=v;
                stats[2]+=v>0;
            }
        }
    free(p.extra); free(rows); return 1;
fail:
    free(p.extra); free(rows); return 0;
}
