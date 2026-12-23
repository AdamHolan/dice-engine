// C2b.6. Analyse an immutable glade. Only the cover mask changes between trials.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "region.h"
#include "glade.h"

enum { RESERVE=1, FIELD=2, ROOT=N/2 };
enum { NONE, OPEN, GAP, SHADE, TRUNK };
typedef struct {
    uint32_t metres,patch;
    uint8_t before,after,cut,zone;
} Cell;
_Static_assert(sizeof(Cell)==12,"survey output");
static Sample land[N];
static Cell out[N];
static uint8_t cover[N],zone[N],seen[N];
static int work[N];

static int eligible(int i)
{
    return land[i].parent>=0 && !land[i].water && !land[i].bank && zone[i]!=RESERVE;
}

static int kind(int i)
{
    if(!eligible(i)) return NONE;
    if(land[i].crown && !out[i].cut) return TRUNK;
    if(cover[i]) return SHADE;
    return land[i].canopy<40?OPEN:GAP;
}

// Crown discs include overlapping trees rooted outside the field.
static int crown(int i,int change)
{
    int gain=0;
    Sample t=land[i];
    for(int x=-1;x<=1;x++) for(int y=-1;y<=1;y++){
        int j=i+x+y*W;
        if(j<0 || j>=N || abs(j%W-i%W)>1) continue;
        int dx=50*x-t.tx,dy=50*y-t.ty;
        if(dx*dx+dy*dy>t.crown*t.crown) continue;
        if(!change && cover[j]==1 && zone[j]==FIELD && eligible(j) && !land[j].crown) gain++;
        cover[j]+=change;
    }
    return gain;
}

// Route lengths follow C2b.5's lowest-effort predecessors, including detours.
static int walks(void)
{
    if(land[ROOT].parent!=ROOT) return 0;
    seen[ROOT]=2;
    for(int i=0;i<N;i++){
        if(land[i].parent<0 || seen[i]) continue;
        int j=i,n=0;
        while(!seen[j]){
            int k=land[j].parent;
            if(k<0 || k>=N || abs(j%W-k%W)>1 || abs(j/W-k/W)>1) return 0;
            work[n++]=j;seen[j]=1;j=k;
        }
        if(seen[j]!=2) return 0;
        while(n){
            int k=work[--n];
            out[k].metres=out[j].metres+(k%W!=j%W && k/W!=j/W?707:500);
            seen[k]=2;j=k;
        }
    }
    for(int i=0;i<N;i++) out[i].metres=(out[i].metres+50)/100;
    return 1;
}

// Four-neighbour components. Never join two patches across a corner.
static void patches(void)
{
    for(int i=0;i<N;i++){
        if(out[i].before!=OPEN || out[i].patch) continue;
        int n=1;
        work[0]=i;out[i].patch=i+1;
        for(int k=0;k<n;k++){
            int a=work[k];
            int adj[]={a-1,a+1,a-W,a+W};
            for(int d=0;d<4;d++){
                int j=adj[d];
                if(j<0 || j>=N || abs(a%W-j%W)>1 || out[j].before!=OPEN || out[j].patch) continue;
                out[j].patch=i+1;work[n++]=j;
            }
        }
    }
}

int main(void)
{
    if(fread(land,sizeof(Sample),N,stdin)!=N || fread(zone,1,N,stdin)!=N || !walks()) return 2;
    int trees=0;
    for(int i=0;i<N;i++){
        out[i].zone=zone[i];
        if(land[i].crown){
            crown(i,1);
            trees+=zone[i]==FIELD;
        }
    }
    for(int i=0;i<N;i++) out[i].before=kind(i);
    patches();
    // A trial thinning budget. Spare mature stands and large trees. Prefer
    // trees that uniquely shade several other field samples.
    int left=trees/10;
    for(int threshold=8;threshold>=0 && left;threshold--){
        for(int i=0;i<N && left;i++){
            Sample t=land[i];
            if(zone[i]!=FIELD || !eligible(i) || !t.crown || t.crown>=50 ||
               t.maturity>=65 || out[i].cut || crown(i,0)<threshold) continue;
            out[i].cut=1;
            crown(i,-1);
            left--;
        }
    }
    for(int i=0;i<N;i++) out[i].after=kind(i);
    return fwrite(out,sizeof(Cell),N,stdout)==N?0:1;
}
