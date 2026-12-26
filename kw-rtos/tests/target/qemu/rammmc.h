/* TEST: an eMMC host for machines that have none, with the device: 8,388,608 blocks with sector addresses, boot areas of 1,024 blocks, 1
 * line. It holds the first blocks of the user area; the others take every write and read as 0. */
#ifndef RAMMMC_H
#define RAMMMC_H

#include <kw/drivers/mmc.h>

#define RAMMMC_BLOCKS   0x800000u
#define RAMMMC_BOOT     1024u
#define RAMMMC_HELD     12u

struct rammmc_data {
    struct kw_mmc_host host;                /* first: the class part */
    volatile uint32_t seen;                 /* commands and changes of the bus that have reached the device */
    volatile uint32_t last;                 /* the last opcode */
    void (*volatile entry)(void);           /* called at the start of the next request, before it asks for its pass, once */
    void (*volatile inside)(void);          /* called in the middle of the next CMD17, once */
    /* The door of the subsystem, for the test: its object is none of the eMMC stack, and the build lets no other name it. */
    int (*door)(const struct kw_device *host, struct kw_mmc_req *req);
    int (*lock)(const struct kw_device *host);
    void (*unlock)(const struct kw_device *host);
    uint8_t medium[RAMMMC_HELD][KW_MMC_BLOCK];
};

#endif /* RAMMMC_H */
