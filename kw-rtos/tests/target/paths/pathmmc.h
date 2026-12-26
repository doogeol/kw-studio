/* An eMMC host whose operations do nothing, so that the instructions of a call are those of the way to the driver. The device behind it
 * says that all is well: 8,388,608 blocks with sector addresses, one line, no boot areas. */
#ifndef PATHMMC_H
#define PATHMMC_H

#include <kw/drivers/mmc.h>

struct pathmmc_data {
    struct kw_mmc_host host;            /* first: the class part */
    uint32_t commands;                  /* calls of request() */
    uint32_t moved;                     /* blocks that they were to move */
};

#endif /* PATHMMC_H */
