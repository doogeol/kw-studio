/* Host tests: which slot a ROM must start, computed from the text of contract 4.1 and 2.3. The tests compare the ROM
 * with this function instead of with a table of results. */
#ifndef REFERENCE_H
#define REFERENCE_H
#include <stdint.h>

struct ref_slot {                       /* what is stored in a slot */
    uint32_t reject;                    /* first failing check of 0x10..0x1B, 0 = usable */
    uint32_t load;                      /* failure while loading, 0x20..0x22, 0 = passes */
    int      confirmed;
    uint32_t version;
};
struct ref_result {
    uint32_t slot, how;                 /* 0, 0 = nothing on this medium starts */
    uint8_t  code[5];                   /* [1..4] reject codes afterwards */
};
/* s[1..4] = the slots of one medium, cmd = the request (0 = none). */
struct ref_result ref_select(const struct ref_slot s[5], uint32_t cmd);
#endif
