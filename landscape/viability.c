// Fixed-footprint connectivity. A crossing joins opposite dry banks only.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "region.h"
#include "habitat.h"
#include "walk_heap.h"

static Site land[N];
static Habitat env[N];
static int parent[N],allowed[N];
static int usable(int i)
{
    return !land[i].water && land[i].slope<=25 && env[i].wet_flood<50;
}
static int difficulty(int i,int wet)
{
    return wet?env[i].wet_difficulty:env[i].difficulty;
}

int main(int argc,char **argv)
{
    // Input header: centre, radius (cells), suitable-only, wet, crossing
    // policy (-1 explicit pairs, 0 none, 1 brooks, 2 brooks + channels).
    (void)argv;
    int header[5];
    if(argc!=1 || fread(header,sizeof(header),1,stdin)!=1 ||
       fread(land,sizeof(Site),N,stdin)!=N || fread(env,sizeof(Habitat),N,stdin)!=N) return 2;
    int start=header[0],r=header[1],strict=header[2],wet=header[3],policy=header[4];
    if(start<0 || start>=N || r<1 || r>W || policy< -1 || policy>2) return 2;
    static uint8_t spans[N]; // horizontal bit 1, vertical bit 2
    if(policy==-1 && fread(spans,1,N,stdin)!=N) return 2;
    for(int i=0;i<N;i++){
        int x=i%W-start%W,y=i/W-start/W;
        allowed[i]=x*x+y*y<=r*r && !land[i].water && (!strict || usable(i));
        cost[i]=INT32_MAX;
        parent[i]=-1;
    }
    if(allowed[start]){
        relax(start,0);
        parent[start]=start;
    }
    while(count){
        int i=pop();
        for(int dy=-1;dy<=1;dy++) for(int dx=-1;dx<=1;dx++){
            if(!dx && !dy) continue;
            int x=i%W+dx,y=i/W+dy;
            if(x<0 || x>=W || y<0 || y>=H) continue;
            int j=y*W+x,extra=0,step=dx&&dy?177:125;
            if(dx && dy && (!allowed[i+dx] || !allowed[i+W*dy])) continue;
            if(land[j].water){
                int kind=land[j].water;
                if((dx && dy) || (kind!=BROOK && kind!=CHANNEL)) continue;
                if(policy==-1 ? !(spans[j]&(dx?1:2)) : kind>policy) continue;
                x+=dx;y+=dy;
                if(x<0 || x>=W || y<0 || y>=H) continue;
                j=y*W+x;
                step=250;
                extra=kind==BROOK?100:300;
            }
            if(!allowed[j]) continue;
            int d=cost[i]+extra+step*(200+difficulty(i,wet)+difficulty(j,wet))/200;
            if(d<cost[j]){
                parent[j]=i;
                relax(j,d);
            }
        }
    }
    return fwrite(cost,sizeof(cost),1,stdout)!=1 || fwrite(parent,sizeof(parent),1,stdout)!=1;
}
