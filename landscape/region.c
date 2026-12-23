// C2b.1. 50 km square, elevations in cm relative to inland sea level.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "region.h"
#define NO_PARENT UINT32_MAX
static int32_t edge_level(int32_t bed) { return bed<0?0:bed; }
#include "surface.h"

typedef struct {
    double sea_tip,half_width,axis,peak,basin,west_woods,north_woods;
} Profile;

// Positions and warp amplitudes in km. Smooth transitions allow regional overlap.
static void relief(Site *s,uint32_t seed,Profile p)
{
    for(int i=0;i<N;i++){
        double x=(i%W)/8.,y=(i/W)/8.;
        double u=x+3*noise(seed+1,x,y,13)+.7*noise(seed+2,x,y,3);
        double v=y+3*noise(seed+3,x,y,11)+.6*noise(seed+4,x,y,2);
        double nw=clamp(1-(.85*u+v)/34), rim=clamp((hypot(u-25,v-25)-8)/21);
        double relief=noise(seed+5,u,v,8)+.35*noise(seed+6,u,v,3)
                     +.1*noise(seed+7,u,v,1)+.024*noise(seed+8,u,v,.38);
        double height=p.basin+.85*(25-u)+rim*rim*92+nw*nw*p.peak
                     +(12+rim*37+nw*133)*relief;
        double width=p.half_width*(1+.32*noise(seed+14,u,v,9));
        double across=(v-p.axis-5*noise(seed+9,u,v,12))/width;
        double trough=2.6*(p.sea_tip-u+12*across*across)+10*relief+6*noise(seed+15,u,v,4);
        // Smooth minimum carves the inlet through the eastern rim.
        double ridge=nw*(7*noise(seed+16,x,y,1.2)+3*noise(seed+17,x,y,.43));
        s[i].bed=lround(50*(height+trough-hypot(height-trough,6))+100*ridge);
    }
}

// Only submerged sites connected to the eastern edge belong to Sweetwater.
static void cover(Site *s,unsigned *queue,uint32_t seed,Profile p)
{
    unsigned n=0;
    for(int i=W-1;i<N;i+=W) if(s[i].bed<0){
        s[i].water=SEA;
        queue[n++]=i;
    }
    for(unsigned k=0;k<n;k++) for(int d=0;d<8;d++){
        int i=queue[k],x=i%W+dx[d],y=i/W+dy[d],j=y*W+x;
        if(inside(x,y)&&s[j].bed<0&&s[j].water!=SEA){
            s[j].water=SEA;
            queue[n++]=j;
        }
    }
    for(int i=0;i<N;i++){
        double x=i%W/8.,y=i/W/8.,grade=0;
        for(int d=0;d<8;d++){
            int a=i%W+dx[d],b=i/W+dy[d];
            if(inside(a,b)) grade=fmax(grade,abs(s[i].bed-s[a+b*W].bed)/(d%2?17678.:12500.));
        }
        s[i].slope=rating(grade*5); // units 0.2% grade
        if(s[i].water==POND && s[i].surface-s[i].bed<145) s[i].water=MARSH;
        if(s[i].water) continue;
        double clearing=noise(seed+11,x,y,4)+.52*noise(seed+12,x,y,1.4)+.31*noise(seed+13,x,y,.39);
        double woods=.48+p.west_woods*clamp((22-x)/15)+p.north_woods*(25-y)/25+.42*clearing;
        s[i].woods=rating(woods);
        s[i].meadow=rating((1-clamp(woods))*clamp(1-12*grade));
    }
}

int main(int argc,char **argv)
{
    if(argc!=9) return 2;
    uint32_t seed=strtoul(argv[1],NULL,10);
    Profile p={atof(argv[2]),atof(argv[3]),atof(argv[4]),atof(argv[5]),
               atof(argv[6]),atof(argv[7]),atof(argv[8])};
    if(!(p.half_width>0)) return 2;
    Site *s=calloc(N,sizeof(*s));
    Flood *q=calloc(1,sizeof(*q));
    if(!s||!q) return 1;
    relief(s,seed,p);
    drain(s,q);
    cover(s,q->order,seed,p);
    int ok=fwrite(s,sizeof(*s),N,stdout)==N;
    free(q);
    free(s);
    return !ok;
}
