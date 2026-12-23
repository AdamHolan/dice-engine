#include <stdint.h>
typedef struct {
    int32_t bed, parent;
    uint8_t water, canopy, maturity, field, friction, bank;
    int8_t tx,ty; // trunk offsets in decimetres
    uint8_t crown, pad[3]; // crown radius in decimetres, 0 for no tree
} Sample;
_Static_assert(sizeof(Sample)==20,"local record");
