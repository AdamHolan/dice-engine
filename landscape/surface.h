// Shared raster kernel. Each caller defines Site, extents, thresholds and edge_level.
#include "noise.h"
static int inside(int x,int y) { return x>=0 && y>=0 && x<W && y<H; }
static const int dx[]={1,1,0,-1,-1,-1,0,1},dy[]={0,1,1,1,0,-1,-1,-1};
typedef struct { unsigned heap[N],order[N],size; } Flood;

static int lower(const Site *s,unsigned a,unsigned b)
{
    return s[a].surface<s[b].surface || (s[a].surface==s[b].surface && a<b);
}
static void push(Flood *q,const Site *s,unsigned i)
{
    unsigned k=q->size++;
    while (k && lower(s,i,q->heap[(k-1)/2])) {
        q->heap[k]=q->heap[(k-1)/2];
        k=(k-1)/2;
    }
    q->heap[k]=i;
}
static unsigned pop(Flood *q,const Site *s)
{
    unsigned root=q->heap[0],last=q->heap[--q->size],k=0;
    while (2*k+1<q->size) {
        unsigned child=2*k+1;
        if (child+1<q->size && lower(s,q->heap[child+1],q->heap[child])) ++child;
        if (!lower(s,q->heap[child],last)) break;
        q->heap[k]=q->heap[child]; k=child;
    }
    q->heap[k]=last;
    return root;
}

// Priority flood from open edges. Each flat drains through an earlier parent.
// All strictly lower neighbours precede this point in removal order.
static void drain(Site *s,Flood *q)
{
    for (int i=0;i<N;++i) {
        s[i].area=1;
        s[i].downstream=NO_PARENT;
        if (i%W==0 || i%W==W-1 || i/W==0 || i/W==H-1) {
            s[i].surface=edge_level(s[i].bed); s[i].downstream=i;
            push(q,s,i);
        }
    }
    for (int k=0;k<N;++k) {
        int i=q->order[k]=pop(q,s);
        double best=0;
        for (int d=0;d<8;++d) {
            int x=i%W+dx[d],y=i/W+dy[d],j=x+y*W;
            if (!inside(x,y)) continue;
            if (s[j].downstream==NO_PARENT) {
                s[j].surface=s[j].bed>s[i].surface?s[j].bed:s[i].surface;
                s[j].downstream=i;
                push(q,s,j);
            }
            double grade=(s[i].surface-s[j].surface)*(d%2?.70710678:1);
            if (s[i].downstream!=(unsigned)i && grade>best) {
                s[i].downstream=j;
                best=grade;
            }
        }
    }
    for (int k=N-1;k>=0;--k) {
        Site *p=s+q->order[k];
        if (p!=s+p->downstream) s[p->downstream].area+=p->area;
        p->water=p->surface-p->bed>=40 ? POND :
                 p->area>=RIVER ? CHANNEL : p->area>=STREAM ? BROOK : DRY;
    }
}
