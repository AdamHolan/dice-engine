// C3. Single-threaded experiment. No household count, culture or destinations
// baked into the search. The caller owns the occupied and protected masks.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
enum { N=401*401, INF=INT32_MAX };
#include "walk_heap.h"

typedef struct {
    uint8_t blocked, reserved, friction, quality;
} Tile;

typedef struct {
    int site, door, score, considered, unsuitable, conflicts, disconnected;
    int example_conflict, example_blocked, runner, second;
} Result;

static int width,height,step;
static const Tile *map;
static int valid(int x,int y){return x>=0 && x<width && y>=0 && y<height;}
static int gap(int a,int b)
{
    int x=abs(a%width-b%width),y=abs(a/width-b/width);
    return x>y?x:y;
}

static void routes(int target,int *dist,int *prev)
{
    count=reached=0;
    for(int i=0;i<width*height;i++){cost[i]=INF;prev[i]=-1;}
    relax(target,0);
    prev[target]=target;
    while(count){
        int i=pop();
        for(int dy=-1;dy<=1;dy++) for(int dx=-1;dx<=1;dx++){
            if(!valid(i%width+dx,i/width+dy)) continue;
            int j=i+dx+dy*width;
            if(map[j].blocked || map[i+dx].blocked || map[i+dy*width].blocked) continue;
            int length=step*(dx&&dy?141:100); // centimetres
            int d=length*(200+map[i].friction+map[j].friction)/200;
            if(cost[i]<=INF-d && cost[i]+d<cost[j]){
                prev[j]=i;
                relax(j,cost[i]+d);
            }
        }
    }
    memcpy(dist,cost,width*height*sizeof(int));
}

// Check the existing shortest path including both shoulders of a diagonal.
// If it enters the proposed house, try a different approach.
static int avoids(const int *prev,int door,int site,int radius)
{
    for(int i=door;prev[i]!=i;i=prev[i]){
        int j=prev[i];
        if(j<0 || gap(site,j)<=radius || gap(site,i/width*width+j%width)<=radius ||
           gap(site,j/width*width+i%width)<=radius) return 0;
    }
    return 1;
}

// Each task supplies a site and weight. The score is 1000 per quality point
// less weighted travel in centimetres and an optional prior-location cost.
int settle(int w,int h,int metres,const Tile *tiles,int radius,int preferred,
           int preference,int nt,const int *targets,const int *weights,
           int *parents,Result *out)
{
    if(!tiles || !targets || !weights || !parents || !out ||
       w<1 || h<1 || w>N/h || metres<1 || metres>100 || radius<0 ||
       radius>=w || radius>=h || preferred<0 || preferred>=w*h ||
       preference<0 || preference>100 || nt<1 || nt>32) return 0;
    width=w;height=h;step=metres;map=tiles;
    int n=w*h;
    for(int k=0;k<nt;k++)
        if(targets[k]<0 || targets[k]>=n || map[targets[k]].blocked ||
           weights[k]<0 || weights[k]>100) return 0;
    int *d=malloc((size_t)n*nt*sizeof(int));
    if(!d) return 0;
    for(int k=0;k<nt;k++) routes(targets[k],d+k*n,parents+k*n);
    Result r={.site=-1,.door=-1,.score=INT32_MIN,.example_conflict=-1,
              .example_blocked=-1,.runner=-1,.second=INT32_MIN};
    for(int i=0;i<n;i++){
        if(!map[i].quality) continue;
        r.considered++;
        int x=i%w,y=i/w,blocked=0,reserved=0;
        if(!valid(x-radius,y-radius)||!valid(x+radius,y+radius)){r.unsuitable++;continue;}
        for(int a=-radius;a<=radius;a++) for(int b=-radius;b<=radius;b++){
            int j=i+a+b*w;
            blocked|=map[j].blocked==1;
            reserved|=map[j].reserved || map[j].blocked==2;
        }
        for(int k=0;k<nt;k++) reserved|=gap(i,targets[k])<=radius;
        if(blocked){r.unsuitable++;continue;}
        if(reserved){r.conflicts++;r.example_conflict=i;continue;}
        int door=-1;
        int64_t best=INT64_MAX;
        for(int side=0;side<4;side++){
            int dx=(int[]){-1,1,0,0}[side]*(radius+1);
            int dy=(int[]){0,0,-1,1}[side]*(radius+1);
            if(!valid(x+dx,y+dy)) continue;
            int j=i+dx+w*dy;
            if(map[j].blocked) continue;
            int64_t travel=0;
            for(int k=0;k<nt;k++){
                if(d[k*n+j]==INF || !avoids(parents+k*n,j,i,radius)){travel=INT64_MAX;break;}
                travel+=(int64_t)d[k*n+j]*weights[k];
            }
            if(travel<best){door=j;best=travel;}
        }
        if(door<0){r.disconnected++;r.example_blocked=i;continue;}
        int64_t score=1000*map[i].quality-best-(int64_t)gap(i,preferred)*step*preference;
        int value=score<INT32_MIN+1?INT32_MIN+1:(int)score;
        if(value>r.score){
            r.runner=r.site;r.second=r.score;
            r.site=i;r.door=door;r.score=value;
        }else if(value>r.second){r.runner=i;r.second=value;}
    }
    *out=r;
    free(d);
    return 1;
}
