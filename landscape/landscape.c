// C2. Metres in a local frame, x east and y south. No settlement lattice.
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { W=161, H=129, N=W*H, STEP=10, STREAM=180, RIVER=1400 };
enum { DRY, BROOK, CHANNEL, POND };
typedef struct {
    int32_t bed, surface;                 // centimetres
    uint16_t downstream, area, distance;  // index, contributing samples, metres
    uint8_t water, ford, slope, flood, soil, woods, stone, sun, travel,
            home, field, access, mill, grove, lookout, shade;
} Site;
_Static_assert(sizeof(Site)==32,"unexpected site layout");

#define NO_PARENT UINT16_MAX
static int32_t edge_level(int32_t bed) { return bed; }
#include "surface.h"

// Smooth relief with a regional tilt. The stream network is derived later.
static double elevation(uint32_t seed,double x,double y)
{
    double a=3.14159265*hash(seed,27,15);
    double u=x+93*noise(seed+1,x,y,360),v=y+93*noise(seed+2,x,y,360);
    return 110+.022*(cos(a)*x+sin(a)*y)+52*noise(seed+3,u,v,620)
           +17*noise(seed+4,u,v,270)+4*noise(seed+5,u,v,112)+.75*noise(seed+6,u,v,50);
}

static void water_distance(Site *s,unsigned *nearest)
{
    for (unsigned i=0;i<N;++i) {
        nearest[i]=i;
        s[i].distance=s[i].water?0:UINT16_MAX;
    }
    // Two raster sweeps approximate distance to mapped water.
    for (int pass=0;pass<2;++pass) for (int k=0;k<N;++k) {
        int i=pass?N-1-k:k;
        for (int d=0;d<8;++d) {
            int x=i%W+dx[d],y=i/W+dy[d],j=x+y*W;
            if (!inside(x,y) || (pass?j<i:j>i)) continue;
            unsigned cost=s[j].distance+(d%2?14:10);
            if (cost<s[i].distance) {
                s[i].distance=cost;
                nearest[i]=nearest[j];
            }
        }
    }
}

static int crossing(const Site *s,int i)
{
    if (s[i].water!=BROOK || s[i].area>900 || s[i].surface!=s[i].bed) return 0;
    int a=s[i].downstream-i;
    if (!a || i%W==0 || i%W==W-1 || i/W==0 || i/W==H-1) return 0;
    int b=(s[i].downstream%W-i%W)*W-(s[i].downstream/W-i/W);
    return !s[i+b].water && !s[i-b].water && abs(s[i+b].bed-s[i].bed)<100 &&
           abs(s[i-b].bed-s[i].bed)<100 && s[i].bed-s[i+a].bed<55;
}

static void derive(uint32_t seed,Site *s,int i,int wet)
{
    Site *p=s+i;
    int x=i%W,y=i/W;
    double gx=(s[i+(x<W-1)].bed-s[i-(x>0)].bed)/(100.*STEP*(x && x<W-1?2:1));
    double gy=(s[i+W*(y<H-1)].bed-s[i-W*(y>0)].bed)/(100.*STEP*(y && y<H-1?2:1));
    double slope=hypot(gx,gy),flat=clamp(1-slope/.22);
    double moist=exp(-p->distance/155.),sun=clamp(.76-1.5*gy);
    double high=fmax(0,(p->bed-s[wet].surface)/100.);
    double flood=exp(-p->distance/65.-high/2.);
    p->shade=rating(.55+2.4*(gx+gy));
    p->slope=rating(slope); p->sun=rating(sun);
    p->flood=rating(flood);
    p->ford=crossing(s,i);
    if (p->water) {
        p->travel=p->ford?75:100;
        return;
    }
    double rock=clamp(2.8*slope+.34*noise(seed+7,x*STEP,y*STEP,180));
    double soil=clamp(.36+.42*moist+.22*sun-.45*rock+.19*noise(seed+8,x*STEP,y*STEP,240));
    double trees=clamp(.23+.32*soil+.13*moist-.4*flood+
                       .57*noise(seed+9,x*STEP,y*STEP,200)+.19*noise(seed+10,x*STEP,y*STEP,65));
    double travel=clamp(.09+1.95*slope+.31*trees+.32*flood);
    double access=(1-travel)*(.65+.35*moist);
    p->soil=rating(soil); p->stone=rating(rock); p->woods=rating(trees);
    p->travel=rating(travel);
    p->home=rating(flat*(1-flood)*(.48+.52*moist)*(1-.28*trees));
    p->field=rating(soil*flat*sun*(1-.5*flood)*(1-.4*trees));
    p->access=rating(access);
    p->mill=rating(exp(-p->distance/44.)*(1-.45*flood)*flat*
                   clamp(s[wet].area/700.)*(s[wet].water==POND?0:1));
    p->grove=rating(trees*(1-.6*flood)*(.65+.35*moist));
    double above=0; int count=0;
    for (int d=0;d<8;++d) {
        int xx=x+dx[d]*12,yy=y+dy[d]*12;
        if (inside(xx,yy)) { above+=p->bed-s[xx+yy*W].bed; ++count; }
    }
    p->lookout=rating(clamp(.45+above/(count*1200.))*flat*(1-.4*trees));
}

// Future supplied terrain can enter the same derivation after sampling.
// Public pilot interface requires an exact buffer size.
int landscape(uint32_t seed,Site *s,size_t bytes)
{
    if (!s || bytes!=N*sizeof(*s)) return 0;
    Flood *q=calloc(1,sizeof(*q));
    if (!q) return 0;
    memset(s,0,bytes);
    for (int i=0;i<N;++i)
        s[i].bed=(int32_t)lround(100*elevation(seed,(i%W)*STEP,(i/W)*STEP));
    drain(s,q);
    water_distance(s,q->heap);
    for (int i=0;i<N;++i) derive(seed,s,i,q->heap[i]);
    free(q);
    return 1;
}
