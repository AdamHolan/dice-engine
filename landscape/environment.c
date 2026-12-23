// C2b.2: a static environmental interpretation of a pinned C2b.1 landscape.
#include <stdio.h>
#include <stdlib.h>
#include "region.h"
#include "noise.h"

#include "habitat.h"
static Site land[N];
static Habitat habitat[N];

// Follow the local catchment, so a nearby stream across a ridge cannot
// inundate this site. Open boundaries have no assumed upstream supply.
static double water_influence(unsigned i, double *bank)
{
    double distance=0;
    for (unsigned j=i; distance<3; ) {
        Site q=land[j];
        if(q.water){
            double rise=fmax(0,((double)land[i].bed-q.surface)/100);
            *bank=exp(-distance/.56-rise/2.4)*(q.water==BROOK?.65:1);
            return exp(-distance/1.25-rise/6);
        }
        unsigned k=q.downstream;
        if(k==j) break;
        distance+=(j%W!=k%W && j/W!=k/W)?.176777:.125;
        j=k;
    }
    *bank=0;
    return 0;
}

static uint8_t walking(double slope,double cover,double stone,double water,double flood)
{
    return rating(.05+.39*slope+.29*cover+.12*stone+
                  .29*clamp((water-.52)/.48)+.38*flood);
}

static Habitat assess(unsigned i,uint32_t seed)
{
    Site t=land[i];
    if(t.water) return (Habitat){0}; // masked in atlas, no crossing inference
    double x=(i%W)/8.,y=(i/W)/8.,slope=t.slope/100.,cover=t.woods/100.;
    double bank,near=water_influence(i,&bank);
    double rock=clamp(.20+.50*slope+.30*noise(seed+101,x,y,6)+.19*noise(seed+102,x,y,2));
    double retention=clamp(.60+.32*noise(seed+103,x,y,4)-.52*rock);
    double runoff=clamp(log1p(t.area)/log(STREAM));
    double ponding=clamp(((double)t.surface-t.bed)/40);
    double moisture=clamp(.19+.30*retention+.28*near+.18*runoff+.12*cover
                          +.24*ponding-.26*slope);
    double flood=clamp(.88*bank+.37*ponding+.23*runoff*(1-slope));
    double soil=clamp(.44+.29*retention+.22*near+.16*cover-.48*rock
                      -.27*slope+.18*noise(seed+104,x,y,2.5));
    double growth=clamp(1-1.65*fabs(moisture-.59));
    double disturbance=clamp(.42+.43*noise(seed+105,x,y,3)+.17*noise(seed+106,x,y,.75));
    double mature=cover>0?clamp(.22+.32*growth+.26*cover+.22*soil
                               -.36*disturbance-.42*flood):0;
    double timber=cover*mature;
    double field=soil*growth*(1-.75*cover)*(1-flood)*(1-slope);
    // Wet spell changes access and water state, never the underlying forest.
    double wet=clamp(moisture+.12+.12*retention);
    double surge=clamp(flood+.33*bank+.17*runoff+.19*ponding);
    return (Habitat){rating(moisture),rating(soil),rating(mature),rating(flood),
        rating(timber),rating(rock),walking(slope,cover,rock,moisture,flood),
        rating(field),rating(cover*(.35+.65*mature)),rating(wet),rating(surge),
        walking(slope,cover,rock,wet,surge)};
}

int main(int argc,char **argv)
{
    if(argc!=2 || fread(land,sizeof(Site),N,stdin)!=N) return 2;
    uint32_t seed=strtoul(argv[1],NULL,10);
    for(unsigned i=0;i<N;i++){
        Site t=land[i];
        if(t.downstream>=N || t.water>MARSH || t.slope>100 || t.woods>100) return 2;
    }
    for(unsigned i=0;i<N;i++) habitat[i]=assess(i,seed);
    return fwrite(habitat,sizeof(Habitat),N,stdout)==N?0:1;
}
