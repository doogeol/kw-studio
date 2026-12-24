/* TEMPORARY stand-in for the header of driver pl080: the part of its data that the class needs. */
#ifndef DRV_PL080_H
#define DRV_PL080_H

#include "kw/drivers/dma.h"

struct pl080_data {
    struct kw_dma_ctlr ctlr;
};

#endif /* DRV_PL080_H */
