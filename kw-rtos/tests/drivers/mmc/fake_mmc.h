/* The test host "kw,sim-mmc": the operations of class mmc straight on the model of an eMMC device. It has no registers and no
 * interrupt; a request takes the time that its clocks take on the bus. It does what struct kw_mmc_ops demands of a host and
 * reports a caller that breaks the rules of the class as a violation of the simulated bus. */
#ifndef FAKE_MMC_H
#define FAKE_MMC_H

#include <kw/drivers/mmc.h>
#include "mmc/mmc_owner.h"
#include "emmc_card_model.h"

struct fake_mmc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data */
    /* Set by the test before probe(); all zero is a host with nothing behind it. */
    struct emmc_card *card;             /* NULL: every command stays without an answer */
    uint8_t  dead;                      /* 1: the controller finishes no command */
    uint16_t max_blocks;                /* most blocks per request; 0: 256 */
    uint8_t  quiet;                     /* 1: whatever reaches the bus is a violation: a test that is refused */
    void (*between)(void);              /* NULL, or called before every command: other threads get their turn */
    void (*entry)(void);                /* NULL, or called at the start of every request, before it asks for its pass */
    /* What the host has done. */
    uint32_t requests, resets;
    uint8_t  in_request;
    uint8_t  width;                     /* data lines in force */
};

#endif /* FAKE_MMC_H */
