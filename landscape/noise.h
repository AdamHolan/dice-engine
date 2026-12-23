#include <stdint.h>
#include <math.h>
static double clamp(double x) { return fmax(0,fmin(1,x)); }
static uint8_t rating(double x) { return (uint8_t)lround(100*clamp(x)); }
static double hash(uint32_t seed, int x, int y)
{
    uint32_t h=seed ^ ((uint32_t)x*0x9e3779b9u) ^ ((uint32_t)y*0x85ebca6bu);
    h^=h>>16; h*=0x7feb352du; h^=h>>15; h*=0x846ca68bu; h^=h>>16;
    return h/2147483648.0-1;
}

static double noise(uint32_t seed, double x, double y, double scale)
{
    x/=scale; y/=scale;
    int i=(int)floor(x),j=(int)floor(y);
    x-=i; y-=j;
    x=x*x*(3-2*x); y=y*y*(3-2*y);
    return (1-y)*((1-x)*hash(seed,i,j)+x*hash(seed,i+1,j))
          + y*((1-x)*hash(seed,i,j+1)+x*hash(seed,i+1,j+1));
}
