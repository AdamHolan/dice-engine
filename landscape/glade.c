// C2b.5. The 401 local samples at 5 m span 17 parent samples at 125 m.
#include <stdio.h>
#include <stdlib.h>
#include "region.h"
#include "habitat.h"
#include "noise.h"
#include "walk_heap.h"

enum { SCALE=25, MID=W/2, OAK=MID*W+MID };
_Static_assert(W==401 && H==401,"fixed survey dimensions");
#include "glade.h"
static Site region[N];
static Habitat habitat[N];
static Sample local[N];
static int origin;
static uint32_t seed;
static double channel[W],level[W];

static int anchor(int x,int y){return origin+x+y*W;}
static double mix(double a,double b,double t){return a+(b-a)*t;}
static double interp(double a,double b,double c,double d,double x,double y)
{
    return mix(mix(a,b,x),mix(c,d,x),y);
}

// This reach has exactly one connected north-to-south brook. Reject other
// topologies rather than inventing an outlet or joining unrelated channels.
static int brook(void)
{
    int prev=-1;
    for(int row=0;row<=16;row++){
        int next=-1;
        for(int x=0;x<=16;x++){
            int j=anchor(x,row);
            if(!region[j].water) continue;
            if(next>=0 || region[j].water!=BROOK) return 0;
            next=j;
        }
        if(next<0) return 0;
        if(row){
            if(region[prev].downstream!=(unsigned)next || region[prev].bed<region[next].bed) return 0;
            for(int k=0;k<=SCALE;k++){
                int y=(row-1)*SCALE+k;
                double t=k/(double)SCALE;
                double bend=sin(t*3.141592653589793)*noise(seed+1,0,y*5,43)*3.7;
                channel[y]=(mix(prev%W,next%W,t*t*(3-2*t))-origin%W)*SCALE+bend;
                level[y]=mix(region[prev].bed,region[next].bed,t);
            }
        }
        prev=next;
    }
    return 1;
}

// Residual noise vanishes at every parent elevation sample.
static double relief(int x,int y)
{
    return 36*noise(seed+2,x,y,66)+12*noise(seed+3,x,y,23)+4*noise(seed+4,x,y,9);
}

static void ground(void)
{
    double knots[17][17];
    for(int y=0;y<=16;y++) for(int x=0;x<=16;x++)
        knots[y][x]=relief(x*125,y*125);
    for(int i=0;i<N;i++){
        int x=i%W,y=i/W,a=x/25,b=y/25;
        if(a==16)a--;
        if(b==16)b--;
        int j=anchor(a,b);
        double u=x/25.-a,v=y/25.-b;
        double z=interp(region[j].bed,region[j+1].bed,region[j+W].bed,region[j+W+1].bed,u,v);
        z+=relief(x*5,y*5)-interp(knots[b][a],knots[b][a+1],knots[b+1][a],knots[b+1][a+1],u,v);
        // Approximate distance to the curved channel in metres.
        double dist=1e9;
        int nearest=y;
        for(int k=y-10;k<=y+10;k++) if(k>=0 && k<H){
            double q=(x-channel[k])*(x-channel[k])+(y-k)*(y-k);
            if(q<dist){dist=q;nearest=k;}
        }
        dist=sqrt(dist)*5;
        double half=4.5+noise(seed+5,0,nearest*5,81);
        Sample *s=&local[i];
        // Supercover the centreline so fast bends cannot open a dry gap.
        int prev=lround(channel[y?y-1:y]),here=lround(channel[y]);
        s->water=dist<=half || (x-prev)*(x-here)<=0;
        s->bank=!s->water && dist<half+10;
        if(s->water) z=level[y];
        else if(dist<45){
            double edge=level[nearest]+47+fmin(26,(dist-half)*3);
            z=mix(z,edge,clamp((45-dist)/33));
        }
        s->bed=lround(z);
        if(s->water) continue;
        // Exclude masked water values from interpolated land characteristics.
        double weights[]={(1-u)*(1-v),u*(1-v),(1-u)*v,u*v};
        int ids[]={j,j+1,j+W,j+W+1};
        double sum=0,cover=0,mature=0,field=0;
        for(int k=0;k<4;k++){
            int h=ids[k];
            if(region[h].water) continue;
            sum+=weights[k];
            cover+=weights[k]*region[h].woods;
            mature+=weights[k]*habitat[h].maturity;
            field+=weights[k]*habitat[h].field;
        }
        if(!sum){ // On the axis of a straight parent reach displaced by a bend.
            int h=anchor(x/25+(x<channel[y]?-1:1),y/25);
            sum=1;cover=region[h].woods;mature=habitat[h].maturity;field=habitat[h].field;
        }
        double patch=.41*noise(seed+6,x*5,y*5,92)+.21*noise(seed+7,x*5,y*5,32);
        s->canopy=rating(cover/(100*sum)+patch);
        s->maturity=rating(mature/(100*sum)+.20*noise(seed+8,x*5,y*5,53));
        s->field=rating(field/(100*sum)-.28*patch-.18*s->bank);
    }
}

// Jittered candidates with a local spacing check. Coordinates are independent
// of the future parcel layout. Reserve the communal planting point.
static void trees(void)
{
    for(int i=0;i<N;i++){
        int x=i%W,y=i/W;
        Sample *s=&local[i];
        if(s->water || s->bank || i==OAK ||
           (hash(seed+9,x,y)+1)*.5>.58*pow(s->canopy/100.,1.55)) continue;
        int tx=lround(21*hash(seed+10,x,y)),ty=lround(21*hash(seed+11,x,y));
        if(x*50+tx<0 || y*50+ty<0 || x*50+tx>20000 || y*50+ty>20000) continue;
        int close=0;
        for(int k=0;k<4;k++){
            int j=i+(int[]){-1,-W-1,-W,-W+1}[k];
            if(j<0 || !local[j].crown || abs(j%W-x)>1) continue;
            int dx=50*(x-j%W)+tx-local[j].tx,dy=50*(y-j/W)+ty-local[j].ty;
            if(dx*dx+dy*dy<35*35) close=1;
        }
        if(close) continue;
        s->tx=tx;s->ty=ty;
        s->crown=lround(13+.46*s->maturity+10*hash(seed+12,x,y));
    }
}

static void paths(void)
{
    for(int i=0;i<N;i++){
        Sample *s=&local[i];
        s->parent=-1;cost[i]=INT32_MAX;
        double brush=noise(seed+13,(i%W)*5,(i/W)*5,36);
        s->friction=rating(.52*s->canopy/100.+.16*(1+brush)+.3*s->bank+.35*(s->crown>0));
    }
    if(local[OAK].water) return;
    relax(OAK,0);
    local[OAK].parent=OAK;
    while(count){
        int i=pop(),x=i%W,y=i/W;
        for(int a=-1;a<=1;a++) for(int b=-1;b<=1;b++){
            if(x+a<0||x+a>=W||y+b<0||y+b>=H) continue;
            int j=i+a+b*W;
            if(local[j].water || local[i+a].water || local[i+b*W].water) continue;
            int d=cost[i]+(a&&b?707:500)*(200+local[i].friction+local[j].friction)/200
                    +3*abs(local[i].bed-local[j].bed);
            if(d<cost[j]){local[j].parent=i;relax(j,d);}
        }
    }
}

int main(int argc,char **argv)
{
    if(argc!=4) return 2;
    int x=atoi(argv[1]),y=atoi(argv[2]);
    if(x<9 || x>=W-9 || y<9 || y>=H-9) return 2;
    seed=strtoul(argv[3],NULL,10);
    origin=(y-8)*W+x-8;
    if(fread(region,sizeof(Site),N,stdin)!=N || fread(habitat,sizeof(Habitat),N,stdin)!=N) return 2;
    if(!brook()) return 3;
    ground();trees();paths();
    return fwrite(local,sizeof(Sample),N,stdout)==N?0:1;
}
