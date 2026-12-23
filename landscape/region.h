#include <stdint.h>
enum { W=401,H=W,N=W*H,STREAM=160,RIVER=1280 };
enum { DRY,BROOK,CHANNEL,POND,SEA,MARSH };
typedef struct {
    int32_t bed,surface;
    uint32_t downstream,area;
    uint8_t water,woods,meadow,slope;
} Site;
_Static_assert(sizeof(Site)==20,"surface wire format");
