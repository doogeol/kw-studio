/* TEMPORARY stand-in for the header of driver dw_mshc: the part of its data that the class needs. */
#ifndef DRV_DW_MSHC_H
#define DRV_DW_MSHC_H

#include <kw/drivers/mmc.h>

struct dw_mshc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data */
};

#endif /* DRV_DW_MSHC_H */
