/* TEMPORARY stand-in for the header of driver dwcmshc: the part of its data that the class needs. */
#ifndef DRV_DWCMSHC_H
#define DRV_DWCMSHC_H

#include <kw/drivers/mmc.h>

struct dwcmshc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data */
};

#endif /* DRV_DWCMSHC_H */
