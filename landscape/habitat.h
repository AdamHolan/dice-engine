#include <stdint.h>
typedef struct {
    uint8_t moisture, fertility, maturity, flood, timber, stone, difficulty,
            field, collection, wet_moisture, wet_flood, wet_difficulty;
} Habitat;
_Static_assert(sizeof(Habitat)==12,"habitat wire format");
