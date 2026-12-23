// Generic seasonal work accounting. Input rows describe work sites in ha,
// net annual food equivalents and one-way km. No settlement or species rules.
#include <stdint.h>
#include <math.h>
#include <string.h>
typedef struct {
    double hours_per_day, walk_speed, loaded_speed, food_mass, payload,
           establish_per_ha, tend_per_ha, harvest_per_ha, cut_hours,
           rounds, transfer_km;
} Rates;
typedef struct {
    double area, food, distance, sites;
} Plot;
typedef struct {
    double setup, tending, harvest, walking, carrying, loads, visits,
           peak, total, food, area;
} Work;

static int valid(double x){return isfinite(x) && x>=0;}
static double trips(double hours,double day,double rounds)
{
    return hours>0?rounds*ceil(hours/(day*rounds)):0;
}

int labour(const Rates *r,const Plot *p,uint32_t n,double cuts,double cut_distance,
           int first,Work *w)
{
    if(!r || !w || (n && !p) || !valid(cuts) || !valid(cut_distance)) return 0;
    if(!(valid(r->hours_per_day) && r->hours_per_day>0 &&
         valid(r->walk_speed) && r->walk_speed>0 &&
         valid(r->loaded_speed) && r->loaded_speed>0 &&
         valid(r->food_mass) && valid(r->payload) && r->payload>0 &&
         valid(r->rounds) && r->rounds>=1 && floor(r->rounds)==r->rounds &&
         valid(r->establish_per_ha) && valid(r->tend_per_ha) &&
         valid(r->harvest_per_ha) && valid(r->cut_hours) && valid(r->transfer_km))) return 0;
    memset(w,0,sizeof(*w));
    if(first && cuts){
        w->setup=cuts*r->cut_hours;
        double shift=r->hours_per_day-2*cut_distance/r->walk_speed;
        if(shift<=0) return 0;
        w->visits=trips(w->setup,shift,1);
        w->walking=w->visits*2*cut_distance/r->walk_speed;
    }
    for(uint32_t j=0;j<n;j++){
        Plot a=p[j];
        if(!valid(a.area) || !valid(a.food) || !valid(a.distance) ||
           !valid(a.sites) || a.sites<1 || a.area==0) return 0;
        double prep=first?a.area*r->establish_per_ha:0;
        double tend=a.area*r->tend_per_ha, harvest=a.area*r->harvest_per_ha;
        double roundtrip=2*a.distance/r->walk_speed;
        double shift=r->hours_per_day-roundtrip;
        if(shift<=0) return 0;
        double hp=trips(prep,shift,1), ht=trips(tend,shift,r->rounds);
        double hh=trips(harvest,shift,1);
        // Allow one local transfer per additional site per round.
        double transfer=(a.sites-1)*r->transfer_km/r->walk_speed;
        double walk=(hp+ht+hh)*roundtrip+transfer*((prep>0)+(tend>0?r->rounds:0)+(harvest>0));
        double loads=ceil(a.food*r->food_mass/r->payload);
        double haul=loads*a.distance*(1/r->walk_speed+1/r->loaded_speed);
        w->area+=a.area;w->food+=a.food;w->setup+=prep;
        w->tending+=tend;w->harvest+=harvest;
        w->visits+=hp+ht+hh;w->loads+=loads;w->walking+=walk;w->carrying+=haul;
        w->peak+=harvest+hh*roundtrip+(harvest>0?transfer:0)+haul;
    }
    w->total=w->setup+w->tending+w->harvest+w->walking+w->carrying;
    return valid(w->total);
}
