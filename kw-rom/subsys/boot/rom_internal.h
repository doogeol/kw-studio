/* Private bridge between the board adapter and the common checked loader. */
#ifndef KW_ROM_INTERNAL_H
#define KW_ROM_INTERNAL_H
#include <kw/boot_policy.h>

struct cand {
    struct kw_img_hdr h;    /* checked header snapshot, never fetched again */
    uint8_t conf, rank;     /* 0 unusable, 1 unconfirmed, 2 confirmed, 3 requested */
};

#ifdef board_boot_policy
uint32_t rom_start_decoded(uint32_t slot, struct cand *c, uint32_t block);
#endif
#endif
